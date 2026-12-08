package main

import (
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/types"
)

// tidy runs at every connect. A chat with ourselves that holds messages stays: it is "message yourself".
func (t *storeTx) tidy(cli *whatsmeow.Client) {
	for _, me := range []types.JID{cli.Store.GetJID(), cli.Store.GetLID()} {
		if !me.IsEmpty() {
			t.dropEmptyChat(me.ToNonAD().String())
		}
	}
	t.dropEmptyGroups()
	t.setName(types.PSAJID.String(), "WhatsApp")
	t.dropArchivedItems()
	t.expireStories(time.Now().Unix())
}

// A cleared group, one we just joined, or one the history sync listed has a time.
func (t *storeTx) dropEmptyGroups() {
	rows, err := t.tx.Query("SELECT jid FROM chats WHERE kind = ? AND last_ts IS NULL", chatGroup)
	if err != nil {
		t.log.Warnf("empty groups: %v", err)
		return
	}
	var jids []string
	for rows.Next() {
		var j string
		if rows.Scan(&j) == nil {
			jids = append(jids, j)
		}
	}
	rows.Close()
	for _, j := range jids {
		t.dropEmptyChat(j)
	}
}

func (t *storeTx) dropArchivedItems() {
	rows, err := t.tx.Query("SELECT jid FROM chats WHERE archived = 1")
	if err != nil {
		t.log.Warnf("archived items: %v", err)
		return
	}
	defer rows.Close()
	for rows.Next() {
		var j string
		if rows.Scan(&j) == nil {
			t.note(j, note{gone: true})
		}
	}
}

func (t *storeTx) dropEmptyChat(jid string) {
	if t.exec("DELETE FROM chats WHERE jid = ? AND NOT EXISTS (SELECT 1 FROM messages WHERE chat = chats.jid)", jid) > 0 {
		t.chats[jid] = true
		t.note(jid, note{gone: true})
	}
}
