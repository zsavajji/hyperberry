package main

import (
	"context"
	"fmt"
	"strings"
	"sync"
	"testing"
	"time"

	"github.com/polymorfa/hypermeow/types"
	waLog "github.com/polymorfa/hypermeow/util/log"
	"github.com/purpshell/meowcaller"
)

type fakeCall struct {
	id    string
	peer  types.JID
	mu    sync.Mutex
	phase meowcaller.CallPhase
	onSt  func(meowcaller.CallPhase)
	onEnd func(string)
	src   meowcaller.AudioSource
	sink  meowcaller.AudioSink
	calls []string                   // "answer", "reject", "hangup", "startvideo", ...
	group *meowcaller.GroupCallState // nil: not a group call
	onGS  func(meowcaller.GroupCallState)

	video, ours, theirs bool
	acceptErr           error // what AcceptVideo returns
	vsink               meowcaller.VideoSink
	onVS                func(meowcaller.VideoState)
	onKey               func()
	sent                []sentAU
	orients             []int
	onPVF               func(meowcaller.ParticipantVideoFrame)
	keyframes           []uint32 // the SSRCs RequestParticipantKeyframe got
}

func (f *fakeCall) ID() string      { return f.id }
func (f *fakeCall) Peer() types.JID { return f.peer }
func (f *fakeCall) State() meowcaller.CallPhase {
	f.mu.Lock()
	defer f.mu.Unlock()
	return f.phase
}
func (f *fakeCall) OnStateChange(fn func(meowcaller.CallPhase)) {
	f.mu.Lock()
	f.onSt = fn
	f.mu.Unlock()
}
func (f *fakeCall) OnEnd(fn func(string)) { f.mu.Lock(); f.onEnd = fn; f.mu.Unlock() }
func (f *fakeCall) Play(s meowcaller.AudioSource) *meowcaller.Player {
	f.src = s
	return meowcaller.NewPlayer()
}
func (f *fakeCall) Receive(s meowcaller.AudioSink) { f.sink = s }
func (f *fakeCall) GroupState() (meowcaller.GroupCallState, bool) {
	if f.group == nil {
		return meowcaller.GroupCallState{}, false
	}
	return *f.group, true
}

// OnGroupState replays the roster inline, as meowcaller's does (its notification queue runs inline
// when idle), so registering it with Calls.mu held deadlocks.
func (f *fakeCall) OnGroupState(fn func(meowcaller.GroupCallState)) {
	f.mu.Lock()
	f.onGS = fn
	gs := f.group
	f.mu.Unlock()
	if gs != nil {
		fn(*gs)
	}
}

// roster is meowcaller sending the roster. OnGroupState is registered on its own goroutine, so it
// may not be in yet.
func (f *fakeCall) roster(gs meowcaller.GroupCallState) {
	for {
		f.mu.Lock()
		fn := f.onGS
		f.mu.Unlock()
		if fn != nil {
			fn(gs)
			return
		}
		time.Sleep(time.Millisecond)
	}
}

func (f *fakeCall) did(what string) {
	f.mu.Lock()
	f.calls = append(f.calls, what)
	f.mu.Unlock()
}

func (f *fakeCall) count(what string) (n int) {
	f.mu.Lock()
	defer f.mu.Unlock()
	for _, c := range f.calls {
		if c == what {
			n++
		}
	}
	return
}

func (f *fakeCall) setPhase(p meowcaller.CallPhase) {
	f.mu.Lock()
	f.phase = p
	fn := f.onSt
	f.mu.Unlock()
	if fn != nil {
		fn(p)
	}
}

// end is meowcaller's finishCall.
func (f *fakeCall) end(reason string) {
	f.mu.Lock()
	if f.phase == meowcaller.CallPhaseEnded {
		f.mu.Unlock()
		return
	}
	f.phase = meowcaller.CallPhaseEnded
	fn := f.onEnd
	f.mu.Unlock()
	if fn != nil {
		fn(reason)
	}
}

func (f *fakeCall) Answer() error {
	f.did("answer")
	f.setPhase(meowcaller.CallPhaseConnecting)
	return nil
}
func (f *fakeCall) Reject() error { f.did("reject"); f.end("rejected"); return nil }
func (f *fakeCall) Hangup() error { f.did("hangup"); f.end("hangup"); return nil }

const (
	annaKey  = "111@lid"
	teamKey  = "120363000000000001@g.us"
	teamName = "Team"
)

// callRig is Calls on a real writer, a fake Hub and a connected UI.
type callRig struct {
	ts   *testServer
	st   *Store
	hub  *fakeHub
	c    *Calls
	ui   *conn
	next *fakeCall // what dial gives
	mu   sync.Mutex
	// What the last dial got, and how many there were.
	target  string
	members []string
	dials   int
}

func newCallRig(t *testing.T) *callRig {
	t.Helper()
	ringStart = func(string) (func(), error) { return func() {}, nil }
	t.Cleanup(func() { ringStart = startRing })
	hub := &fakeHub{}
	hub.install(t)
	ts := newTestServer(t)
	db, err := openChats(t.TempDir() + "/c.db")
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(func() { db.Close() })
	st := newStore(db, ts.Server, waLog.Noop)
	t.Cleanup(st.close)
	r := &callRig{ts: ts, st: st, hub: hub}
	r.c = newCalls(st, ts.Server, waLog.Noop)
	r.c.ready = func(chat string) (string, error) { return "Anna", nil }
	r.c.resolve = func(peer types.JID) (string, string) { return annaKey, "Anna" }
	r.c.chatName = func(chat string) string { return teamName }
	r.c.isSelf = func(j types.JID) bool { return j.ToNonAD().String() == "999@lid" }
	r.c.dial = func(_ context.Context, target string, video bool, members []string) (liveCall, error) {
		r.mu.Lock()
		defer r.mu.Unlock()
		r.target, r.members, r.dials = target, members, r.dials+1
		return r.next, nil
	}
	r.ui = ts.login(t)
	return r
}

func (r *callRig) fake(id string) *fakeCall {
	return &fakeCall{id: id, peer: types.NewJID("111", types.HiddenUserServer), phase: meowcaller.CallPhaseRinging}
}

// ev reads the next call event, skipping the store's.
func (r *callRig) ev(t *testing.T) map[string]any {
	t.Helper()
	for {
		if m := r.ui.read(t); m["ev"] == "call" {
			return m
		}
	}
}

func (r *callRig) want(t *testing.T, state, reason string) map[string]any {
	t.Helper()
	m := r.ev(t)
	if m["state"] != state || m["reason"] != reason {
		t.Fatalf("event %v; want %s/%q", m, state, reason)
	}
	return m
}

func (r *callRig) req(cmd, id string) error {
	_, err := r.ts.handlers[cmd]([]byte(fmt.Sprintf(`{"id":%q,"chat":%q}`, id, annaKey)))
	return err
}

// row is the call row of id, after the writer and the notifier caught up: text, out, state, extra,
// and the chat's unread count. ok is false when there is none.
func (r *callRig) row(t *testing.T, id string) (text string, out bool, state int, extra string, unread int, ok bool) {
	t.Helper()
	flush(t, r.st)
	var ex *string
	err := r.st.db.QueryRow(`SELECT text, out, state, extra, (SELECT unread FROM chats WHERE jid = ?2)
FROM messages WHERE chat = ?2 AND id = ?1 AND kind = ?3`, "call-"+id, annaKey, msgNotice).Scan(&text, &out, &state, &ex, &unread)
	if err != nil {
		return "", false, 0, "", 0, false
	}
	if ex != nil {
		extra = *ex
	}
	return text, out, state, extra, unread, true
}

// groupFake is a call bound to the Team group, started by Anna.
func (r *callRig) groupFake(id string) *fakeCall {
	f := r.fake(id)
	f.group = &meowcaller.GroupCallState{GroupJID: types.NewJID("120363000000000001", types.GroupServer)}
	return f
}

// groupRow is the call row of id in the Team group's chat: its text and the chat's unread count and
// kind; ok is false when there is no row or no chat.
func (r *callRig) groupRow(t *testing.T, id string) (text string, unread, kind int, ok bool) {
	t.Helper()
	flush(t, r.st)
	err := r.st.db.QueryRow(`SELECT m.text, c.unread, c.kind FROM messages m JOIN chats c ON c.jid = m.chat
WHERE m.chat = ? AND m.id = ? AND m.kind = ?`, teamKey, "call-"+id, msgNotice).Scan(&text, &unread, &kind)
	return text, unread, kind, err == nil
}

func (r *callRig) answered(t *testing.T, f *fakeCall) {
	t.Helper()
	r.c.offer(f)
	r.want(t, "ringing", "")
	if err := r.req("call.answer", f.id); err != nil {
		t.Fatal(err)
	}
	r.want(t, "connecting", "")
	f.setPhase(meowcaller.CallPhaseActive)
	r.want(t, "active", "")
	r.c.mu.Lock()
	r.c.cur.since -= 5000 // five seconds of talk
	r.c.mu.Unlock()
}

// quiet fails if a `call` event comes within d.
func (r *callRig) quiet(t *testing.T, d time.Duration) {
	t.Helper()
	end := time.Now().Add(d)
	for {
		r.ui.SetReadDeadline(end)
		line, err := r.ui.r.ReadBytes('\n')
		if err != nil {
			return
		}
		if strings.Contains(string(line), `"ev":"call"`) {
			t.Fatalf("an event nobody should have sent: %s", line)
		}
	}
}
