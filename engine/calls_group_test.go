package main

import (
	"encoding/json"
	"fmt"
	"sync"
	"sync/atomic"
	"testing"
	"time"

	waBinary "github.com/polymorfa/hypermeow/binary"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
	"github.com/purpshell/meowcaller"
)

// A group call meowcaller can't reconnect ends as failed (it leaves group calls open).
func TestGroupReconnectGivesUp(t *testing.T) {
	defer func(d time.Duration) { groupReconnectLimit = d }(groupReconnectLimit)
	groupReconnectLimit = 50 * time.Millisecond
	r := newCallRig(t)
	f := r.groupFake("GR1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	if err := r.req("call.answer", f.id); err != nil {
		t.Fatal(err)
	}
	f.setPhase(meowcaller.CallPhaseActive)
	f.setPhase(meowcaller.CallPhaseReconnecting)
	for i := 0; i < 20; i++ {
		if m := r.ev(t); m["state"] == "ended" {
			if m["reason"] != "failed" {
				t.Errorf("ended as %v", m["reason"])
			}
			return
		}
	}
	t.Fatal("the call did not end")
}

func TestCallStartGroup(t *testing.T) {
	r := newCallRig(t)
	group := "120363000000000001@g.us"
	f := r.fake("G1")
	f.phase = meowcaller.CallPhaseCalling
	r.next = f
	res, err := r.ts.handlers["call.start"]([]byte(fmt.Sprintf(`{"chat":%q,"members":["1@lid","2@lid"]}`, group)))
	if err != nil {
		t.Fatal(err)
	}
	if m, _ := res.(map[string]string); m["id"] != "G1" {
		t.Errorf("reply: %v", res)
	}
	r.mu.Lock()
	target, members := r.target, fmt.Sprint(r.members)
	r.mu.Unlock()
	if target != group || members != "[1@lid 2@lid]" {
		t.Errorf("dial got %q %s", target, members)
	}
	if m := r.want(t, "calling", ""); m["group"] != true || m["chat"] != group {
		t.Errorf("event: %v", m)
	}
	if err := r.req("call.hangup", "G1"); err != nil {
		t.Fatal(err)
	}
	r.want(t, "ended", "hangup")
	flush(t, r.st)
}

// A group call's roster comes in the `call` event as people: us left out, names looked up once and
// sent as they arrive, and an event only when the people change.
func TestGroupRoster(t *testing.T) {
	r := newCallRig(t)
	var lookups sync.Map
	r.c.resolve = func(p types.JID) (string, string) {
		n, _ := lookups.LoadOrStore(p.User, new(int32))
		atomic.AddInt32(n.(*int32), 1)
		return "k" + p.User, "N" + p.User
	}
	r.c.photo = func(key string) string { return "/p/" + key }
	f := r.fake("GR1")
	f.phase = meowcaller.CallPhaseCalling
	r.next = f
	if err := r.raw("call.start", fmt.Sprintf(`{"chat":%q,"members":["1@lid","2@lid"]}`, teamKey)); err != nil {
		t.Fatal(err)
	}
	if p, ok := r.want(t, "calling", "")["people"].([]any); !ok || len(p) != 0 {
		t.Errorf("people before the roster: %v", p)
	}

	lid := func(u string) types.JID { return types.NewJID(u, types.HiddenUserServer) }
	gs := meowcaller.GroupCallState{Participants: []meowcaller.GroupCallParticipant{
		{JID: lid("999"), State: "connected"}, {JID: lid("1"), State: "connected"}, {JID: lid("2"), State: "outgoing"},
	}}
	// The first event may still have empty names; read until they are in.
	people := func(want string) {
		t.Helper()
		var m map[string]any
		for i := 0; i < 4 && fmt.Sprint(m["people"]) != want; i++ {
			m = r.ev(t)
		}
		if got := fmt.Sprint(m["people"]); got != want {
			t.Fatalf("people %s; want %s", got, want)
		}
	}
	f.roster(gs)
	people("[map[connected:true jid:1@lid name:N1 photo:/p/k1 tile:-1 video:false] map[connected:false jid:2@lid name:N2 photo:/p/k2 tile:-1 video:false]]")

	// The same roster again: nothing new to say.
	f.roster(gs)
	r.quiet(t, 200*time.Millisecond)

	// Someone joins: an event at once, no second lookup.
	gs.Participants[2].State = "connected"
	f.roster(gs)
	people("[map[connected:true jid:1@lid name:N1 photo:/p/k1 tile:-1 video:false] map[connected:true jid:2@lid name:N2 photo:/p/k2 tile:-1 video:false]]")
	for _, u := range []string{"1", "2"} {
		if n, _ := lookups.Load(u); n == nil || atomic.LoadInt32(n.(*int32)) != 1 {
			t.Errorf("lookups of %s: %v", u, n)
		}
	}
	if _, ok := lookups.Load("999"); ok {
		t.Error("we were looked up")
	}

	if err := r.req("call.hangup", "GR1"); err != nil {
		t.Fatal(err)
	}
	r.want(t, "ended", "hangup")
	flush(t, r.st)
}

func TestCallStartGroupBadRequest(t *testing.T) {
	r := newCallRig(t)
	group := "120363000000000001@g.us"
	many := make([]string, 32)
	for i := range many {
		many[i] = fmt.Sprintf("%d@lid", i+1)
	}
	list, _ := json.Marshal(many)
	for name, body := range map[string]string{
		"none":       fmt.Sprintf(`{"chat":%q}`, group),
		"one":        fmt.Sprintf(`{"chat":%q,"members":["1@lid"]}`, group),
		"thirty-two": fmt.Sprintf(`{"chat":%q,"members":%s}`, group, list),
	} {
		if err := r.raw("call.start", body); err == nil || err.(*Error).Code != "bad_request" {
			t.Errorf("%s: %v", name, err)
		}
	}
	r.mu.Lock()
	defer r.mu.Unlock()
	if r.dials != 0 {
		t.Errorf("dialled %d times", r.dials)
	}
}

// An incoming call bound to a group rings as the group's, and its rows go in the group's chat,
// made as a group when it didn't exist.
func TestGroupOfferInGroupChat(t *testing.T) {
	r := newCallRig(t)
	f := r.groupFake("GO1")
	r.c.offer(f)
	m := r.want(t, "ringing", "")
	if m["chat"] != teamKey || m["group"] != true || m["by"] != "Anna" {
		t.Errorf("ringing event: %v", m)
	}
	f.end("")
	r.want(t, "ended", "hangup")
	if text, unread, kind, ok := r.groupRow(t, "GO1"); !ok || text != "missed_call" || unread != 1 || kind != chatGroup {
		t.Errorf("missed group call: %q unread=%d kind=%d ok=%v", text, unread, kind, ok)
	}
	if _, _, _, _, _, ok := r.row(t, "GO1"); ok {
		t.Error("the row went in the starter's chat")
	}
	var ring bool
	for _, c := range r.hub.take() {
		if c.op == "add" && c.item.id == callItemID(teamKey) {
			ring = c.item.alert && c.item.title == teamName && c.item.body == "Incoming group voice call"
		}
	}
	if !ring {
		t.Error("no ring item for the group")
	}
}

func TestGroupOfferBusyInGroupChat(t *testing.T) {
	r := newCallRig(t)
	f := r.fake("GB1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	g := r.groupFake("GB2")
	r.c.offer(g)
	for i := 0; g.count("reject") == 0 && i < 200; i++ {
		time.Sleep(10 * time.Millisecond)
	}
	if g.count("reject") != 1 {
		t.Fatal("the group offer wasn't rejected")
	}
	if text, unread, kind, ok := r.groupRow(t, "GB2"); !ok || text != "missed_call" || unread != 1 || kind != chatGroup {
		t.Errorf("turned-away group call: %q unread=%d kind=%d ok=%v", text, unread, kind, ok)
	}
	if _, _, _, _, _, ok := r.row(t, "GB2"); ok {
		t.Error("the row went in the starter's chat")
	}
}

func TestEndedGroupOfferLogged(t *testing.T) {
	r := newCallRig(t)
	offer := func(id string, attrs waBinary.Attrs) *events.CallOffer {
		e := &events.CallOffer{Data: &waBinary.Node{Tag: "offer", Attrs: attrs}}
		e.CallID, e.From, e.Timestamp = id, types.NewJID("111", types.HiddenUserServer), time.Unix(1700000000, 0)
		e.GroupJID = types.NewJID("120363000000000001", types.GroupServer)
		return e
	}
	r.c.endedOffer(offer("GE1", waBinary.Attrs{"is_call_ended": "1"}))
	if text, unread, kind, ok := r.groupRow(t, "GE1"); !ok || text != "missed_call" || unread != 1 || kind != chatGroup {
		t.Fatalf("ended group offer: %q unread=%d kind=%d ok=%v", text, unread, kind, ok)
	}
	if _, _, _, _, _, ok := r.row(t, "GE1"); ok {
		t.Error("the row went in the starter's chat")
	}
	r.c.endedOffer(offer("GE2", waBinary.Attrs{"terminate_reason": "accepted_elsewhere"}))
	if _, _, _, ok := r.groupRow(t, "GE2"); ok {
		t.Error("a group call taken elsewhere wrote a row")
	}
}
