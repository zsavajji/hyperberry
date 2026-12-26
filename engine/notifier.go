package main

import (
	"database/sql"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"runtime"
	"sort"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

// Tests swap these for a recorder.
var (
	hubOpenFn    = udsOpen
	hubCloseFn   = udsClose
	hubAccountFn = udsAccount
	hubItemFn    = udsItem
	hubRemoveFn  = udsRemove
)

// uiState is what each UI last said with ui.state ("" is the app, "card" the Hub card): a chat on
// screen in any fullscreen UI doesn't alert.
type uiState struct {
	mu    sync.Mutex
	slots map[string]uiSlot
}

type uiSlot struct {
	fullscreen bool
	open       string
}

func (u *uiState) set(ui string, fullscreen bool, open string) {
	u.mu.Lock()
	if u.slots == nil {
		u.slots = map[string]uiSlot{}
	}
	u.slots[ui] = uiSlot{fullscreen, open}
	u.mu.Unlock()
}

func (u *uiState) seen(chat string) bool {
	u.mu.Lock()
	defer u.mu.Unlock()
	for _, v := range u.slots {
		if v.fullscreen && v.open == chat {
			return true
		}
	}
	return false
}

// appShown: the app itself, not the Hub card, is on screen, so a call opens its call screen.
func (u *uiState) appShown() bool {
	u.mu.Lock()
	defer u.mu.Unlock()
	return u.slots[""].fullscreen
}

func (u *uiState) shown() bool {
	u.mu.Lock()
	defer u.mu.Unlock()
	for _, v := range u.slots {
		if v.fullscreen {
			return true
		}
	}
	return false
}

func (u *uiState) openChat() string {
	u.mu.Lock()
	defer u.mu.Unlock()
	for _, v := range u.slots {
		if v.fullscreen && v.open != "" {
			return v.open
		}
	}
	return ""
}

// note: add lets the item be created, else only an existing one changes; gone removes the item and
// does nothing else. ts is unix seconds.
type note struct {
	add, alert, gone bool
	title, preview   string
	unread           int
	ts               int64
}

// hubItem: an archived chat has no item. Call it after the row has its new values.
func (t *storeTx) hubItem(chat string, add, alert bool) {
	n, ok := t.hubNote(chat)
	if !ok {
		return
	}
	n.add, n.alert = add, alert && n.unread > 0 && !t.st.ui.seen(chat)
	t.note(chat, n)
}

// hubCall: a finished call has an item of its own. The chat's item stays as it is.
func (t *storeTx) hubCall(cs *callState, secs int, missed bool) {
	n, ok := t.hubNote(cs.chat)
	if !ok || n.gone {
		return
	}
	c := loggedCall{ID: loggedCallID(cs.chat, cs.id), Title: n.title, Body: callText(cs.vid.f.video, cs.out, missed, secs), TS: cs.offer * 1000}
	if missed && n.unread != 0 { // 0 when the chat is muted
		c.Unread = 1
	}
	t.st.nt.callLogged(c, c.Unread > 0 && !t.st.ui.seen(cs.chat))
}

// hubNote is what the Hub should say of a chat; gone when it is archived.
func (t *storeTx) hubNote(chat string) (note, bool) {
	var name, preview sql.NullString
	var last sql.NullInt64
	var unread int
	var muted int64
	var archived bool
	err := t.tx.QueryRow("SELECT name, last_preview, unread, muted_until, archived, last_ts FROM chats WHERE jid = ?", chat).
		Scan(&name, &preview, &unread, &muted, &archived, &last)
	if err != nil {
		return note{}, false
	}
	if archived {
		return note{gone: true}, true
	}
	if muted > time.Now().Unix() && unread > 0 {
		unread = 0 // a muted chat's item shows read, so no LED and no Hub splat
	}
	title := name.String
	if title == "" {
		title, _, _ = strings.Cut(chat, "@")
	}
	if title == "" {
		title = "Unknown"
	}
	ts := last.Int64
	if ts == 0 {
		ts = time.Now().Unix() // a chat with no message yet
	}
	return note{title: title, preview: preview.String, unread: unread, ts: ts}, true
}

// notifyIncoming: call it after addUnread and setLast.
func (t *storeTx) notifyIncoming(chat string) {
	if isChannel(chat) {
		return
	}
	if t.st.backlog != nil {
		t.st.backlog[chat] = true
		return
	}
	t.hubItem(chat, true, true)
}

func (t *storeTx) endBacklog() {
	chats := t.st.backlog
	t.st.backlog = nil
	for chat := range chats {
		t.hubItem(chat, true, true)
	}
}

// note: the last note in a batch wins, but keeps an earlier add or alert. A gone note wins over
// those: apply checks it first.
func (t *storeTx) note(chat string, n note) {
	if t.notes == nil {
		t.notes = map[string]note{}
	}
	if old, ok := t.notes[chat]; ok {
		n.add = n.add || old.add
		n.alert = n.alert || old.alert && n.unread > 0
	}
	t.notes[chat] = n
}

// hubState is hub.json; it tells an item add from an update.
type hubState struct {
	Account bool         `json:"account"`
	Actions int          `json:"actions"`
	Items   []string     `json:"items"`
	Calls   []loggedCall `json:"calls,omitempty"`
}

// hubActionSet: the Hub fixes an account's actions and icons when it is added (an account update
// fails with uds 501), so bump this to have the account added again.
const hubActionSet = 5

// Notifier makes every UDS call from one locked goroutine, never inside the store's writer.
type Notifier struct {
	in      chan func()
	done    chan struct{}
	log     waLog.Logger
	path    string // prefs.json
	state   string // hub.json
	assets  string // our public assets, where the Hub looks for the icons
	open    func(assets string) (fresh bool, err error)
	drop    func() // closes the connection, after the Hub restarted
	account func(add bool) error
	item    func(it hubItem, add bool) error
	remove  func(id string) error

	mu     sync.Mutex
	prefs  prefs
	closed bool

	// lost: the Hub came back without our account; nothing more goes to it this run.
	lost   atomic.Bool
	told   atomic.Int32
	onLost func() // set before any Hub work

	// Only the run goroutine touches these.
	ready   bool            // registered with the Hub
	acct    bool            // our account is in the Hub
	actions int             // the hubActionSet it was added with
	items   map[string]bool // chats with an item in the Hub
	calls   []loggedCall    // the finished calls in the Hub, oldest first
}

func newNotifier(dir string, log waLog.Logger) *Notifier {
	n := &Notifier{in: make(chan func(), 64), done: make(chan struct{}), log: log,
		path: filepath.Join(dir, "prefs.json"), state: filepath.Join(dir, "hub.json"),
		// dir is /accounts/1000/appdata/<pkg>/data; the Hub reads public assets from /apps/<pkg>/public/.
		assets: "/apps/" + filepath.Base(filepath.Dir(dir)) + "/public/",
		open:   hubOpenFn, drop: hubCloseFn, items: map[string]bool{}}
	account, item, remove := hubAccountFn, hubItemFn, hubRemoveFn
	n.account = func(add bool) error { return n.reconnect(func() error { return account(add) }) }
	n.item = func(it hubItem, add bool) error { return n.reconnect(func() error { return item(it, add) }) }
	n.remove = func(id string) error { return n.reconnect(func() error { return remove(id) }) }
	if b, err := os.ReadFile(n.path); err == nil && json.Unmarshal(b, &n.prefs) == nil {
		if n.prefs.Language != nil {
			setLanguage(*n.prefs.Language)
		}
		// Before the session dials: the stored choice holds from the first lookup.
		useCloudflareDNS(n.prefs.CloudflareDNS != nil && *n.prefs.CloudflareDNS)
	}
	var hs hubState
	if b, err := os.ReadFile(n.state); err == nil && json.Unmarshal(b, &hs) == nil {
		n.acct, n.actions, n.calls = hs.Account, hs.Actions, hs.Calls
		for _, c := range hs.Items {
			n.items[c] = true
		}
	}
	go n.run()
	return n
}

// run: BPS and UDS belong to a thread, so it keeps this one.
func (n *Notifier) run() {
	runtime.LockOSThread()
	defer close(n.done)
	for f := range n.in {
		f()
	}
}

// opened: a registration new to the Hub means it holds nothing of ours, whatever hub.json says.
func (n *Notifier) opened() bool {
	if n.lost.Load() {
		return false
	}
	if n.ready {
		return true
	}
	fresh, err := n.open(n.assets)
	if err != nil {
		n.log.Warnf("hub: register: %v", err)
		return false
	}
	n.ready = true
	if fresh {
		n.acct, n.items, n.calls = false, map[string]bool{}, nil
		n.save()
	}
	n.log.Infof("hub: registered, new to the Hub: %v", fresh)
	return true
}

var errHubLost = errors.New("the Hub is lost until the next start")

// reconnect: the Hub (sys.pim.messages) restarts now and then, and UDS is a PPS object it serves;
// after that every call fails with ENXIO and the library never reconnects. A Hub that comes back
// without our account is not filled again: it is lost until the next start.
func (n *Notifier) reconnect(call func() error) error {
	if n.lost.Load() {
		return errHubLost
	}
	err := call()
	if !hubDead(err) {
		return err
	}
	n.log.Warnf("hub: %v, the Hub is gone: registering again", err)
	n.drop()
	n.ready = false
	fresh, oerr := n.open(n.assets)
	if oerr != nil {
		n.log.Warnf("hub: register: %v", oerr)
		return err
	}
	n.ready = true
	if !fresh {
		return call()
	}
	n.log.Warnf("hub: the Hub came back without our account: no more Hub calls until the next start")
	n.lost.Store(true)
	n.acct, n.items, n.calls = false, map[string]bool{}, nil
	n.save()
	if n.onLost != nil {
		n.onLost()
	}
	return errHubLost
}

// hubLost tells the first three UI runs; only a hello's body counts as one.
func (n *Notifier) hubLost(b map[string]any, hello bool) map[string]any {
	if n.lost.Load() && n.told.Load() < 3 {
		b["hubLost"] = true
		if hello {
			n.told.Add(1)
		}
	}
	return b
}

func (n *Notifier) save() {
	hs := hubState{n.acct, n.actions, make([]string, 0, len(n.items)), n.calls}
	for c := range n.items {
		hs.Items = append(hs.Items, c)
	}
	sort.Strings(hs.Items)
	b, _ := json.Marshal(hs)
	if err := writeAtomic(n.state, b); err != nil {
		n.log.Warnf("hub: save: %v", err)
	}
}

func (n *Notifier) ensureAccount() {
	if !n.opened() {
		return
	}
	// The items go with a re-added account; each comes back with its chat's next message.
	again := n.acct && n.actions < hubActionSet
	if again {
		n.dropAccount()
	}
	if n.acct {
		return
	}
	if err := n.account(true); err != nil {
		n.log.Warnf("hub: add account: %v", err)
		return
	}
	n.acct, n.actions = true, hubActionSet
	n.save()
	if again {
		n.log.Infof("hub: account added again for its new actions")
	} else {
		n.log.Infof("hub: account added")
	}
}

func (n *Notifier) dropAccount() {
	if !n.opened() {
		return
	}
	if err := n.account(false); err != nil {
		n.log.Debugf("hub: remove account: %v", err) // normally nothing was there
	}
	n.acct, n.items, n.calls = false, map[string]bool{}, nil
	n.save()
	n.log.Infof("hub: account removed")
}

func (n *Notifier) apply(chat string, nt note) {
	if nt.gone {
		n.forget(chat)
		n.dropCalls(callsOf(chat))
		return
	}
	if nt.unread == 0 { // the chat was read, its missed calls with it
		n.setCalls(callsOf(chat), 0)
	}
	if !n.opened() {
		return
	}
	known := n.items[chat]
	if !known && !nt.add {
		return
	}
	n.ensureAccount()
	if !n.acct {
		return
	}
	known = n.items[chat] // a re-added account holds none
	if !known && !nt.add {
		return
	}
	body := nt.preview
	if !n.notifyPreview() {
		body = ""
		if nt.unread != 0 {
			body = word("New message")
		}
	}
	unread := nt.unread
	if unread < 0 {
		unread = 1 // marked unread by hand
	}
	it := hubItem{hubItemID(chat), nt.title, body, unread, nt.ts * 1000, nt.alert}
	// hub.json and the Hub may disagree: if the call is refused, the other one is tried.
	add := !known
	err := n.item(it, add)
	if err != nil && (!known || nt.add) {
		add = !add
		err = n.item(it, add)
	}
	verb := "update"
	if add {
		verb = "add"
	}
	if err != nil {
		n.log.Warnf("hub: %s %s: %v", verb, chat, err)
		return
	}
	n.log.Infof("hub: %s %s alert=%v", verb, chat, nt.alert)
	if !known {
		n.items[chat] = true
		n.save()
	}
}

// forget: a refusal only logs, as the item may be gone already.
func (n *Notifier) forget(chat string) {
	if !n.opened() || !n.items[chat] {
		return
	}
	if err := n.remove(hubItemID(chat)); err != nil {
		n.log.Warnf("hub: remove %s: %v", chat, err)
	}
	delete(n.items, chat)
	n.save()
	n.log.Infof("hub: remove %s", chat)
}

// removeItem: the Hub asked, so the item is there even when hub.json lost track of it.
func (n *Notifier) removeItem(chat string) {
	n.queue(func() {
		if n.opened() {
			n.items[chat] = true
			n.forget(chat)
		}
	}, "the removal")
}

// ponytail: a full queue (64 behind a stuck UDS) drops work rather than block the writer; grow it or block if drops show up.
func (n *Notifier) queue(f func(), what string) {
	n.mu.Lock()
	defer n.mu.Unlock()
	if n.closed {
		return
	}
	select {
	case n.in <- f:
	default:
		n.log.Warnf("notifier is behind, dropping %s", what)
	}
}

func (n *Notifier) send(notes map[string]note) {
	if len(notes) == 0 {
		return
	}
	n.queue(func() {
		for chat, nt := range notes {
			n.apply(chat, nt)
		}
	}, "the notes")
}

func (n *Notifier) link() { n.queue(n.ensureAccount, "the link") }

func (n *Notifier) unlink() { n.queue(n.dropAccount, "the unlink") }

func (n *Notifier) close() {
	n.mu.Lock()
	n.closed = true
	close(n.in)
	n.mu.Unlock()
	<-n.done
}

// writeAtomic: a crash leaves the old file.
func writeAtomic(path string, b []byte) error {
	tmp := path + ".tmp"
	err := os.WriteFile(tmp, b, 0o600)
	if err == nil {
		err = os.Rename(tmp, path)
	}
	return err
}
