package main

import (
	"fmt"
	"testing"
)

// logged: the finished calls the Hub was told of since the last take, by op and item.
func (r *callRig) logged(t *testing.T) (out []string) {
	t.Helper()
	flush(t, r.st)
	for _, c := range r.hub.take() {
		if c.item.id == callItemID(annaKey) || hubCallRE.FindString(c.item.id) == "" {
			continue // the ringing item, the account
		}
		out = append(out, fmt.Sprintf("%s %s unread=%d alert=%v", c.op, c.item.body, c.item.unread, c.item.alert))
	}
	return out
}

func wantLog(t *testing.T, got []string, want ...string) {
	t.Helper()
	if fmt.Sprint(got) != fmt.Sprint(want) {
		t.Errorf("hub got %q; want %q", got, want)
	}
}

func TestHubCallLog(t *testing.T) {
	r := newCallRig(t)
	// Ours, unanswered: an item, read and silent.
	f := r.fake("C1")
	r.next = f
	if err := r.req("call.start", annaKey); err != nil {
		t.Fatal(err)
	}
	r.ev(t)
	f.end("rejected")
	r.want(t, "ended", "declined")
	r.row(t, "C1")
	wantLog(t, r.logged(t), "add Outgoing voice call unread=0 alert=false")

	// Missed: unread, with an alert; told again, nothing.
	f = r.fake("D1")
	r.c.offer(f)
	r.want(t, "ringing", "")
	f.end("")
	r.want(t, "ended", "hangup")
	r.row(t, "D1")
	wantLog(t, r.logged(t), "add Missed voice call unread=1 alert=true")
	r.c.writeRow(&callState{id: "D1", chat: annaKey, name: "Anna", offer: 1}, "missed_call", -1, true)
	r.row(t, "D1")
	wantLog(t, r.logged(t))

	// The chat is read: so is the call. The one of ours was already.
	r.st.ops <- func(tx *storeTx) {
		tx.tx.Exec("UPDATE chats SET unread = 0 WHERE jid = ?", annaKey)
		tx.hubItem(annaKey, false, false)
	}
	r.row(t, "D1")
	wantLog(t, r.logged(t), "update Missed voice call unread=0 alert=false")

	// The Hub's menu: the call's item alone, and the ringing item's id touches none.
	id := loggedCallID(annaKey, "D1")
	r.st.nt.callAction(hubMarkUnread, id)
	r.st.nt.callAction(hubDelete, callItemID(annaKey))
	wantLog(t, r.logged(t), "update Missed voice call unread=1 alert=false")
	r.st.nt.callAction(hubDelete, id)
	flush(t, r.st)
	if it := only(t, r.hub.take(), "remove"); it.id != id {
		t.Errorf("removed %s", it.id)
	}
	if _, _, _, _, _, ok := r.row(t, "D1"); !ok {
		t.Error("the Hub's Delete took the call out of the chat")
	}
	if got := hubChat("pim:" + id); got != annaKey {
		t.Errorf("a tap on the item finds %q", got)
	}
}

func TestHubCallsKept(t *testing.T) {
	h := &fakeHub{}
	h.install(t)
	dir := t.TempDir()
	notifier(h, dir, func(n *Notifier) {
		for i := 0; i < hubCallsKept+2; i++ {
			n.callLogged(loggedCall{ID: loggedCallID("a", fmt.Sprint("c", i)), TS: int64(i)}, false)
		}
	})
	got := notifier(h, dir, func(n *Notifier) { // from hub.json
		n.queue(func() {
			if len(n.calls) != hubCallsKept || n.calls[0].TS != 2 {
				t.Errorf("%d calls kept, the oldest %v", len(n.calls), n.calls[0])
			}
		}, "the test")
		n.send(map[string]note{"a": {gone: true}}) // a deleted chat takes its calls along
	})
	if len(got) != 1+hubCallsKept {
		t.Errorf("a deleted chat: %s", ops(got))
	}
}

func TestCallText(t *testing.T) {
	for _, c := range []struct {
		video, out, missed bool
		secs               int
		want               string
	}{
		{false, true, false, 192, "Outgoing voice call, 3:12"},
		{true, false, false, 3725, "Incoming video call, 1:02:05"},
		{true, false, true, -1, "Missed video call"},
		{false, false, true, 0, "Missed voice call"},
	} {
		if got := callText(c.video, c.out, c.missed, c.secs); got != c.want {
			t.Errorf("%q; want %q", got, c.want)
		}
	}
}
