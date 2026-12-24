package main

import (
	"testing"
	"time"

	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
)

func TestReceiptsKeepTheEarliestTimes(t *testing.T) {
	tx, _ := newTestTx(t)
	tx.ensureChat(tc, chatUser)
	tx.insertMessage(msgRow{Chat: tc, ID: "1", TS: 10, Out: true, State: stateSent, Kind: msgText})
	tx.insertMessage(msgRow{Chat: tc, ID: "in", TS: 11, Kind: msgText})
	tx.addReceipt(tc, "1", "p", "Pia", "delivered", 20)
	tx.addReceipt(tc, "1", "p", "Pia", "delivered", 15) // another of their devices, earlier
	tx.addReceipt(tc, "1", "p", "Pia", "delivered", 30)
	tx.addReceipt(tc, "1", "p", "Pia", "read", 40)
	tx.addReceipt(tc, "in", "p", "Pia", "read", 40)   // not ours
	tx.addReceipt(tc, "gone", "p", "Pia", "read", 40) // not here
	if n := count(t, tx, "SELECT count(*) FROM receipts"); n != 1 {
		t.Fatalf("%d rows", n)
	}
	if n := count(t, tx, "SELECT count(*) FROM receipts WHERE delivered = 15 AND read = 40 AND played IS NULL AND sender_name = 'Pia'"); n != 1 {
		t.Error("the times are wrong")
	}
	tx.deleteMessage(tc, "1")
	if n := count(t, tx, "SELECT count(*) FROM receipts"); n != 0 {
		t.Errorf("%d rows after the delete", n)
	}
}

func TestReceiptsFollowAMergedChat(t *testing.T) {
	tx, _ := newTestTx(t)
	const lid = "9@lid"
	tx.ensureChat(tc, chatUser)
	tx.insertMessage(msgRow{Chat: tc, ID: "1", TS: 10, Out: true, State: stateSent, Kind: msgText})
	tx.addReceipt(tc, "1", tc, "", "read", 40)
	mergeChat(tx, tc, lid)
	if n := count(t, tx, "SELECT count(*) FROM receipts WHERE chat = ? AND sender = ? AND read = 40", lid, lid); n != 1 {
		t.Error("the receipt didn't move")
	}
}

// The user's report of 2026-12-23: a sent message took the server's later time and fell below the ones after it.
func TestSentAsNeverPassesALaterRow(t *testing.T) {
	tx, _ := newTestTx(t)
	tx.ensureChat(tc, chatUser)
	for _, m := range []msgRow{{ID: "a", TS: 10, Out: true}, {ID: "b", TS: 11, Out: true}, {ID: "in", TS: 12}} {
		m.Chat, m.Kind = tc, msgText
		tx.insertMessage(m)
	}
	order := func() (s string) {
		tx.tx.QueryRow("SELECT group_concat(id, ' ') FROM (SELECT id FROM messages WHERE chat = ? ORDER BY ts, rowid)", tc).Scan(&s)
		return
	}
	tx.sentAs(tc, "a", 13, stateSent)
	if got := order(); got != "a b in" {
		t.Errorf("after a's answer: %s", got)
	}
	tx.sentAs(tc, "b", 14, stateSent)
	if got := order(); got != "a b in" {
		t.Errorf("after b's answer: %s", got)
	}
	tx.insertMessage(msgRow{Chat: tc, ID: "c", TS: 13, Out: true, Kind: msgText})
	tx.sentAs(tc, "c", 16, stateSent) // nothing after it: the server's time
	if _, ts := stateOf(t, tx, "c"); ts != 16 {
		t.Errorf("the newest took %d", ts)
	}
	tx.insertMessage(msgRow{Chat: tc, ID: "d", TS: 90, Out: true, Kind: msgText})
	tx.sentAs(tc, "d", 20, stateSent) // the phone's clock was ahead
	if _, ts := stateOf(t, tx, "d"); ts != 20 {
		t.Errorf("a clock ahead left %d", ts)
	}
}

// From WhatsApp's event to the row, in a group and in a 1:1 chat.
func TestReceiptEventsReachTheTable(t *testing.T) {
	st, cli := historyFixture(t)
	group := types.NewJID("120363000000000001", types.GroupServer)
	person := types.NewJID("4915700000007", types.DefaultUserServer)
	ann, bob := types.NewJID("111", types.HiddenUserServer), types.NewJID("222", types.HiddenUserServer)
	insertOurs(st, group.String(), msgRow{ID: "G1", TS: 10, Kind: msgText})
	insertOurs(st, person.String(), msgRow{ID: "P1", TS: 10, Kind: msgText})
	send := func(chat, who types.JID, id string, typ types.ReceiptType, at int64) {
		who.Device = 3
		st.handle(cli, &events.Receipt{MessageSource: types.MessageSource{Chat: chat, Sender: who, IsGroup: chat == group},
			MessageIDs: []types.MessageID{id}, Type: typ, Timestamp: time.Unix(at, 0)})
	}
	send(group, ann, "G1", types.ReceiptTypeDelivered, 20)
	send(group, ann, "G1", types.ReceiptTypeRead, 30)
	send(group, bob, "G1", types.ReceiptTypeDelivered, 25)
	send(person, person, "P1", types.ReceiptTypeDelivered, 21)
	send(person, person, "P1", types.ReceiptTypeRead, 31)
	eventually(t, st, 1, "SELECT count(*) FROM receipts WHERE chat = ? AND sender = ? AND delivered = 20 AND read = 30", group.String(), ann.String())
	eventually(t, st, 1, "SELECT count(*) FROM receipts WHERE chat = ? AND sender = ? AND delivered = 25 AND read IS NULL", group.String(), bob.String())
	eventually(t, st, 1, "SELECT count(*) FROM receipts WHERE sender = chat AND delivered = 21 AND read = 31")
}
