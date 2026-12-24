package main

import (
	"context"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
)

// keepReceipt notes who got, read or played our messages, and when: the Message info page. key is the chat's; in a 1:1 chat
// the person is the chat itself, as in reactions.
func (st *Store) keepReceipt(ctx context.Context, t *storeTx, cli *whatsmeow.Client, key string, e *events.Receipt) {
	col := map[types.ReceiptType]string{types.ReceiptTypeDelivered: "delivered", types.ReceiptTypeRead: "read",
		types.ReceiptTypePlayed: "played"}[e.Type]
	if col == "" {
		return
	}
	who, name := key, ""
	if e.Chat.Server == types.GroupServer {
		if e.Sender.IsEmpty() {
			return
		}
		who = chatKey(ctx, t, cli.Store.LIDs, e.Sender, e.SenderAlt)
		name = resolveName(ctx, cli, e.Sender, e.SenderAlt, "")
	}
	ts := e.Timestamp.Unix()
	if e.Timestamp.IsZero() {
		ts = time.Now().Unix()
	}
	for _, id := range e.MessageIDs {
		t.addReceipt(key, id, who, name, col, ts)
	}
}

// addReceipt keeps the earliest time: each of a person's devices sends its own. col is one of the table's three times.
// ponytail: never pruned, a row per member for each message of ours in a group; prune by age if chats.db grows.
func (t *storeTx) addReceipt(chat, id, who, name, col string, ts int64) {
	if t.exec(`INSERT INTO receipts(chat, msg, sender, sender_name, `+col+`)
SELECT ?1, ?2, ?3, NULLIF(?4, ''), ?5 WHERE EXISTS (SELECT 1 FROM messages WHERE chat = ?1 AND id = ?2 AND out = 1 AND deleted = 0)
ON CONFLICT(chat, msg, sender) DO UPDATE SET `+col+` = excluded.`+col+`
WHERE receipts.`+col+` IS NULL OR receipts.`+col+` > excluded.`+col, chat, id, who, name, ts) > 0 {
		t.changed(chat, id)
	}
}

func moveReceipts(tx *storeTx, from, to string) {
	tx.exec("UPDATE OR IGNORE receipts SET chat = ? WHERE chat = ?", to, from)
	tx.exec("DELETE FROM receipts WHERE chat = ?", from)
	tx.exec("UPDATE OR IGNORE receipts SET sender = ?1 WHERE chat = ?1 AND sender = ?2", to, from)
	tx.exec("DELETE FROM receipts WHERE chat = ? AND sender = ?", to, from)
}
