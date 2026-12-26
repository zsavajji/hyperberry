package main

import (
	"errors"
	"fmt"
	"slices"
	"testing"
	"time"

	waBinary "github.com/polymorfa/hypermeow/binary"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
	waLog "github.com/polymorfa/hypermeow/util/log"
	"github.com/purpshell/meowcaller"
)

func TestCallRows(t *testing.T) {
	r := newCallRig(t)

	// Theirs, answered: a call row with its length, nothing unread.
	f := r.fake("A1")
	r.answered(t, f)
	f.end("hangup")
	r.want(t, "ended", "hangup")
	if text, out, state, extra, unread, ok := r.row(t, "A1"); !ok || text != "call" || out || state != stateRead ||
		extra != `{"secs":5}` || unread != 0 {
		t.Errorf("answered in: %q out=%v state=%d %s unread=%d ok=%v", text, out, state, extra, unread, ok)
	}

	// Ours, answered.
	f = r.fake("B1")
	f.phase = meowcaller.CallPhaseCalling
	r.next = f
	if err := r.req("call.start", ""); err != nil {
		t.Fatal(err)
	}
	if m := r.want(t, "calling", ""); m["group"] != false || m["by"] != "" || m["people"] != nil {
		t.Errorf("a person's call event: group %v by %v people %v", m["group"], m["by"], m["people"])
	}
	f.setPhase(meowcaller.CallPhaseActive)
	r.want(t, "active", "")
	r.c.mu.Lock()
	r.c.cur.since -= 3000
	r.c.mu.Unlock()
	if err := r.req("call.hangup", "B1"); err != nil {
		t.Fatal(err)
	}
	r.want(t, "ended", "hangup")
	if text, out, state, extra, _, ok := r.row(t, "B1"); !ok || text != "call" || !out || state != stateSent || extra != `{"secs":3}` {
		t.Errorf("answered out: %q out=%v state=%d %s ok=%v", text, out, state, extra, ok)
	}

	// Ours, declined by them: a call row, no length.
	f = r.fake("C1")
	f.phase = meowcaller.CallPhaseCalling
	r.next = f
	r.req("call.start", "")
	r.want(t, "calling", "")
	f.end("rejected")
	r.want(t, "ended", "declined")
	if text, out, _, extra, _, ok := r.row(t, "C1"); !ok || text != "call" || !out || extra != "" {
		t.Errorf("unanswered out: %q out=%v %q ok=%v", text, out, extra, ok)
	}

	// Theirs, never answered (they hung up, WhatsApp's reason empty): missed, unread, the Hub.
	r.hub.take()
	f = r.fake("D1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	f.end("")
	r.want(t, "ended", "hangup")
	if text, out, _, extra, unread, ok := r.row(t, "D1"); !ok || text != "missed_call" || out || extra != "" || unread != 1 {
		t.Errorf("missed: %q out=%v %q unread=%d ok=%v", text, out, extra, unread, ok)
	}
	calls := r.hub.take()
	var ring, gone, chatItem bool
	for _, c := range calls {
		switch {
		case c.op == "add" && c.item.id == callItemID(annaKey):
			ring = c.item.alert && c.item.body == "Incoming voice call" && c.item.title == "Anna"
		case c.op == "remove" && c.item.id == callItemID(annaKey):
			gone = true
		case (c.op == "add" || c.op == "update") && c.item.id == loggedCallID(annaKey, "D1"):
			chatItem = c.item.alert && c.item.body == "Missed voice call" && c.item.unread == 1
		}
	}
	if !ring || !gone || !chatItem {
		t.Errorf("hub: ring item %v, removed %v, missed item %v: %v", ring, gone, chatItem, calls)
	}

	// Theirs, declined by us: missed too, and the other side hears it.
	f = r.fake("E1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	if err := r.req("call.reject", "E1"); err != nil {
		t.Fatal(err)
	}
	r.want(t, "ended", "declined")
	if text, _, _, _, unread, ok := r.row(t, "E1"); !ok || text != "missed_call" || unread != 2 || f.count("reject") != 1 {
		t.Errorf("declined by us: %q unread=%d ok=%v", text, unread, ok)
	}

	// Answered on another device of ours: no row.
	f = r.fake("F1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	f.end("accepted_elsewhere")
	r.want(t, "ended", "elsewhere")
	if _, _, _, _, _, ok := r.row(t, "F1"); ok {
		t.Error("elsewhere wrote a row")
	}
	if _, _, _, _, unread, _ := r.row(t, "E1"); unread != 2 {
		t.Errorf("elsewhere changed unread: %d", unread)
	}
}

// A lost media link is a flag on the event, not a state: the state and since stay.
func TestCallReconnecting(t *testing.T) {
	r := newCallRig(t)
	f := r.fake("R1")
	r.answered(t, f)
	r.c.mu.Lock()
	since := float64(r.c.cur.since)
	r.c.mu.Unlock()
	if r.c.reconnecting() {
		t.Error("reconnecting before the link was lost")
	}

	f.setPhase(meowcaller.CallPhaseReconnecting)
	if m := r.want(t, "active", ""); m["reconnecting"] != true || m["since"] != since {
		t.Errorf("link lost: %v", m)
	}
	if !r.c.reconnecting() {
		t.Error("not reconnecting after the link was lost")
	}

	f.setPhase(meowcaller.CallPhaseActive)
	if m := r.want(t, "active", ""); m["reconnecting"] != false || m["since"] != since {
		t.Errorf("link back: %v", m)
	}
	if r.c.reconnecting() {
		t.Error("still reconnecting after the link came back")
	}
}

func TestCallEventSequenceAndHello(t *testing.T) {
	r := newCallRig(t)
	f := r.fake("S1")
	r.c.offer(f)
	r.want(t, "ringing", "")

	// A UI that comes while it rings finds the call right after the hello reply.
	late := r.ts.dial(t)
	late.send(t, fmt.Sprintf(`{"@":"h","cmd":"hello","token":%q,"proto":1}`, r.ts.token))
	if m := late.read(t); m["ok"] != true {
		t.Fatal(m)
	}
	if m := late.read(t); m["ev"] != "call" || m["state"] != "ringing" || m["chat"] != annaKey || m["out"] != false ||
		m["id"] != "S1" || m["since"] != float64(0) {
		t.Errorf("after hello: %v", m)
	}

	if err := r.req("call.answer", "nope"); err == nil || err.(*Error).Code != "not_found" {
		t.Errorf("answer of another id: %v", err)
	}
	r.req("call.answer", "S1")
	r.want(t, "connecting", "")
	f.setPhase(meowcaller.CallPhaseActive)
	if m := r.want(t, "active", ""); m["since"].(float64) == 0 {
		t.Errorf("active without since: %v", m)
	}
	f.setPhase(meowcaller.CallPhaseActive) // the same phase twice is one event
	r.c.drop()                             // the connection went
	m := r.want(t, "ended", "offline")
	if m["since"].(float64) == 0 || f.count("hangup") != 1 {
		t.Errorf("ended: %v, hangups %d", m, f.count("hangup"))
	}
	if r.c.cur != nil {
		t.Error("the call is still live")
	}
	if err := r.req("call.hangup", "S1"); err == nil || err.(*Error).Code != "not_found" {
		t.Errorf("hangup after the end: %v", err)
	}
}

func TestCallPicture(t *testing.T) {
	r := newCallRig(t)
	r.c.picture = func(chat string) string { return "/full/" + chat }
	r.c.offer(r.fake("P1"))
	for i := 0; ; i++ {
		if m := r.ev(t); m["picture"] == "/full/"+annaKey {
			break
		} else if i == 4 {
			t.Fatalf("no event carried the picture; last %v", m)
		}
	}
}

func TestSecondOfferRejected(t *testing.T) {
	r := newCallRig(t)
	f := r.fake("P1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	g := r.fake("P2")
	r.c.offer(g)
	for i := 0; g.count("reject") == 0 && i < 200; i++ {
		time.Sleep(10 * time.Millisecond)
	}
	if g.count("reject") != 1 {
		t.Fatal("the second offer wasn't rejected")
	}
	if text, _, _, _, unread, ok := r.row(t, "P2"); !ok || text != "missed_call" || unread != 1 {
		t.Errorf("second offer's row: %q unread=%d ok=%v", text, unread, ok)
	}
	if f.count("reject") != 0 || r.c.cur == nil || r.c.cur.id != "P1" {
		t.Error("the first call was disturbed")
	}
	// And a call of ours is busy.
	if err := r.req("call.start", ""); err == nil || err.(*Error).Code != "busy" {
		t.Errorf("start while live: %v", err)
	}
}

func TestSimCalls(t *testing.T) {
	ts := newTestServer(t)
	registerSimCalls(ts.Server)
	c := ts.login(t)
	c.send(t, `{"@":"1","cmd":"call.start","chat":"x"}`)
	if m := c.read(t); errCode(m) != "simulated" {
		t.Errorf("%v", m)
	}
	c.send(t, `{"@":"2","cmd":"call.answer","id":"x"}`)
	if m := c.read(t); errCode(m) != "not_found" {
		t.Errorf("%v", m)
	}
	// A video call's answer carries a bool "video": it must reach the handler, not fail the envelope.
	c.send(t, `{"@":"3","cmd":"call.answer","id":"x","video":true}`)
	if m := c.read(t); errCode(m) != "not_found" {
		t.Errorf("video answer: %v", m)
	}
}

func TestCallReasonAndRing(t *testing.T) {
	for raw, want := range map[string]string{
		"": "hangup", "hangup": "hangup", "rejected": "declined", "accepted_elsewhere": "elsewhere",
		"busy": "busy", "timeout": "no_answer", "server:404": "failed", "offer_failed": "failed", "odd": "failed",
	} {
		if got := callReason(raw); got != want {
			t.Errorf("callReason(%q) = %s, want %s", raw, got, want)
		}
	}
	dir := t.TempDir()
	tone := dir + "/tone.m4a"
	pps := dir + "/cat.phone"
	write := func(p, s string) {
		if err := writeAtomic(p, []byte(s)); err != nil {
			t.Fatal(err)
		}
	}
	old := ringPPS
	ringPPS = pps
	defer func() { ringPPS = old }()
	write(pps, "@cat.phone\nsound::on\ntone::"+tone+"\nvib_len:n:500\n")
	if got := ringFile(ringPPS); got != tone {
		t.Errorf("phone's tone: %s", got)
	}
	if got := ringFile(dir + "/none"); got != "" {
		t.Errorf("no PPS: %q", got)
	}
	status, global := dir+"/status", dir+"/global"
	if !ringAllowed(status, global) {
		t.Error("no PPS at all: should ring")
	}
	write(status, "@status\nsound::off\nvolume::70\n")
	write(global, "@global\nmode::normal\nmodeid::silent\n")
	if ringAllowed(status, global) {
		t.Error("silent mode rang")
	}
	write(global, "@global\nmodeid::phoneonly\n")
	if !ringAllowed(status, global) {
		t.Error("phone only didn't ring")
	}
	write(status, "@status\nsound::on\n")
	write(global, "@global\nmodeid::normal\n")
	if !ringAllowed(status, global) {
		t.Error("normal mode didn't ring")
	}
}

func TestCallSilence(t *testing.T) {
	r := newCallRig(t)
	stops := make(chan struct{}, 4)
	ringStart = func(string) (func(), error) { return func() { stops <- struct{}{} }, nil }
	f := r.fake("S1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	r.hub.take()
	if err := r.req("call.silence", "nope"); err == nil {
		t.Error("silence of an unknown call: no error")
	}
	for i := 0; i < 2; i++ { // the second is a no-op
		if err := r.req("call.silence", "S1"); err != nil {
			t.Fatal(err)
		}
	}
	select {
	case <-stops:
	case <-time.After(2 * time.Second):
		t.Fatal("the ringtone was not stopped")
	}
	for _, c := range r.hub.take() {
		if c.op == "remove" {
			t.Fatalf("silence removed the Hub item: %v", c)
		}
	}
	f.end("")
	r.want(t, "ended", "hangup")
	r.row(t, "S1") // lets the notifier catch up
	gone := false
	for _, c := range r.hub.take() {
		gone = gone || c.op == "remove" && c.item.id == callItemID(annaKey)
	}
	if !gone {
		t.Error("the Hub item stayed after the call ended")
	}
}

// A call that rang while the engine was off comes as an offer already over: a missed call, once;
// one another device took makes no row, nor does a live offer.
func TestEndedOffer(t *testing.T) {
	r := newCallRig(t)
	offer := func(id string, attrs waBinary.Attrs, kids ...waBinary.Node) *events.CallOffer {
		e := &events.CallOffer{Data: &waBinary.Node{Tag: "offer", Attrs: attrs, Content: kids}}
		e.CallID, e.From, e.Timestamp = id, types.NewJID("111", types.HiddenUserServer), time.Unix(1700000000, 0)
		return e
	}
	r.c.endedOffer(offer("O1", waBinary.Attrs{"is_call_ended": "1"}))
	if text, out, _, _, unread, ok := r.row(t, "O1"); !ok || text != "missed_call" || out || unread != 1 {
		t.Fatalf("ended offer: %q out=%v unread=%d ok=%v", text, out, unread, ok)
	}
	r.c.endedOffer(offer("O1", waBinary.Attrs{"is_call_ended": "1"})) // delivered again
	if _, _, _, _, unread, _ := r.row(t, "O1"); unread != 1 {
		t.Fatalf("the same call counted twice: unread %d", unread)
	}
	r.c.endedOffer(offer("O2", waBinary.Attrs{"terminate_reason": "accepted_elsewhere"}))
	r.c.endedOffer(offer("O3", waBinary.Attrs{}))
	for _, id := range []string{"O2", "O3"} {
		if _, _, _, _, _, ok := r.row(t, id); ok {
			t.Fatalf("%s wrote a row", id)
		}
	}
	r.c.missedOffer(offer("O3", waBinary.Attrs{})) // the same, handed over by meowcaller as too old to ring
	if text, _, _, _, _, ok := r.row(t, "O3"); !ok || text != "missed_call" {
		t.Fatalf("stale offer: %q ok=%v", text, ok)
	}
	r.c.endedOffer(offer("O4", waBinary.Attrs{"is_call_ended": "1"}, waBinary.Node{Tag: "video"}))
	if text, _, _, _, _, ok := r.row(t, "O4"); !ok || text != "missed_video_call" {
		t.Fatalf("video: %q ok=%v", text, ok)
	}
}

func TestPlayRing(t *testing.T) {
	var asked []string
	start := func(file string) (func(), error) {
		asked = append(asked, file)
		if file == "/gone.mp3" {
			return nil, errors.New("no such file")
		}
		return func() {}, nil
	}
	for _, c := range []struct{ files, want []string }{
		{[]string{"/mine.mp3", "/phone.m4a", "/stock.wav"}, []string{"/mine.mp3"}},
		{[]string{"", "/phone.m4a", "/stock.wav"}, []string{"/phone.m4a"}},
		{[]string{"/gone.mp3", "", "/stock.wav"}, []string{"/gone.mp3", "/stock.wav"}},
	} {
		asked = nil
		if stop := playRing(start, waLog.Noop, c.files...); stop == nil || !slices.Equal(asked, c.want) {
			t.Errorf("%q asked %q, want %q", c.files, asked, c.want)
		}
	}
}

// The Hub item's alert has its own sound: it comes once the ringtone plays, and there is none with the app on screen.
func TestRingBeforeAlert(t *testing.T) {
	r := newCallRig(t)
	added := func() (items []hubItem) {
		for _, c := range r.hub.take() {
			if c.op == "add" {
				items = append(items, c.item)
			}
		}
		return
	}
	var early int
	ringStart = func(string) (func(), error) {
		time.Sleep(50 * time.Millisecond)
		early = len(added())
		return func() {}, nil
	}
	wait := func() hubItem {
		t.Helper()
		for end := time.Now().Add(2 * time.Second); time.Now().Before(end); time.Sleep(10 * time.Millisecond) {
			if it := added(); len(it) == 1 {
				return it[0]
			}
		}
		t.Fatal("no Hub item")
		return hubItem{}
	}
	f := r.fake("R1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	if it := wait(); !it.alert || early != 0 {
		t.Errorf("behind another app: alert %v, %d items before the ringtone", it.alert, early)
	}
	f.end("")
	r.want(t, "ended", "hangup")
	flush(t, r.st)
	r.hub.take()

	r.st.ui.set("", true, "")
	f = r.fake("R2")
	r.c.offer(f)
	r.want(t, "ringing", "")
	if it := wait(); it.alert {
		t.Error("an alert with the app on screen")
	}
	f.end("")
	r.want(t, "ended", "hangup")
}
