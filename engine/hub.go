package main

import (
	"encoding/hex"
	"errors"
	"fmt"
	"regexp"
	"strconv"
	"strings"
	"time"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

// The item MIMEs (chat and call) and the actions are repeated in hub_qnx.go's C and in bar-descriptor.xml: keep them in step.
const (
	hubAccount    = 1212305497 // "HBRY"
	hubMarkRead   = "com.zsavajji.hyperberry.MARKREAD"
	hubMarkUnread = "com.zsavajji.hyperberry.MARKUNREAD"
	// The Hub's own Delete, brokered by the item's MIME type; an action of ours would show a second Delete.
	hubDelete = "bb.action.DELETE"
	// Mark Prior Read sends the cut-off as epoch ms text ("1796104799999\n") and leaves the walk to us.
	hubMarkPrior = "bb.action.MARKPRIORREAD"
)

// hubPace spaces the item updates of a Mark Prior Read: a burst of a few dozen UDS calls hangs
// the Hub.
var hubPace = 250 * time.Millisecond

type invocation struct {
	action, mime, uri string
	data              []byte
}

// udsError is a UDS call's non-zero return: an errno, or one of UDS's own codes from 501.
type udsError int

func (e udsError) Error() string { return fmt.Sprintf("uds %d", int(e)) }

// hubDead: an errno (ENXIO after a Hub restart) or UDS_ERROR_DISCONNECTED (502) means the connection is gone.
func hubDead(err error) bool {
	var e udsError
	return errors.As(err, &e) && (e == 502 || e > 0 && e < 500)
}

// hubItem: ts in milliseconds; alert means sound, LED and the instant preview.
type hubItem struct {
	id, title, body string
	unread          int
	ts              int64
	alert           bool
}

// hubItemID hex-encodes the chat key, so the id carries nothing the Hub or a shell could trip on.
func hubItemID(chat string) string { return "chat_" + hex.EncodeToString([]byte(chat)) }

// hubCallRE matches a call's item id: ringing, or with the call's own id after the chat's, over.
var hubCallRE = regexp.MustCompile(`call_[0-9a-f]+(?:_[0-9a-f]+)?`)

var hubChatRE = regexp.MustCompile(`(?:chat|call)_([0-9a-f]+)`)

// hubChat finds an item id anywhere in s (the Hub puts it in the URI or the data); "" when none.
func hubChat(s string) string {
	m := hubChatRE.FindStringSubmatch(s)
	if m == nil {
		return ""
	}
	b, err := hex.DecodeString(m[1])
	if err != nil {
		return ""
	}
	return string(b)
}

func hubActions(srv *Server, in <-chan invocation, remove func(chat string), whole func() bool,
	prior func(ms int64) []string, call func(action, id string), log waLog.Logger) {
	for inv := range in {
		if inv.action == hubMarkPrior {
			ms, err := strconv.ParseInt(strings.TrimSpace(string(inv.data)), 10, 64)
			if err != nil {
				log.Warnf("%s: no cut-off in %q", inv.action, inv.data)
				continue
			}
			for i, chat := range prior(ms) {
				if i > 0 {
					time.Sleep(hubPace)
				}
				if _, err := srv.Call("chat.set", map[string]any{"chat": chat, "unread": false}); err != nil {
					log.Warnf("%s %s: %v", inv.action, chat, err)
				}
			}
			continue
		}
		if inv.action != hubMarkRead && inv.action != hubMarkUnread && inv.action != hubDelete {
			continue // START, TIMER_FIRED and the like need nothing
		}
		if id := hubCallRE.FindString(inv.uri + " " + string(inv.data)); id != "" {
			call(inv.action, id) // the item alone, never the chat
			continue
		}
		chat := hubChat(inv.uri + " " + string(inv.data))
		if chat == "" {
			log.Warnf("%s: no chat in the invocation: uri %q data %q", inv.action, inv.uri, inv.data)
			continue
		}
		if inv.action == hubDelete {
			if !whole() {
				remove(chat)
			} else if _, err := srv.Call("chat.delete", map[string]any{"chat": chat}); err != nil {
				log.Warnf("%s %s: %v", inv.action, chat, err)
			}
			continue
		}
		req := map[string]any{"chat": chat, "unread": inv.action == hubMarkUnread}
		if _, err := srv.Call("chat.set", req); err != nil {
			log.Warnf("%s %s: %v", inv.action, chat, err)
		}
	}
}

// unreadBefore: the chats whose Hub item shows unread (not archived, muted or a channel).
func (st *Store) unreadBefore(ms int64) []string {
	rows, err := st.db.Query(`SELECT jid FROM chats WHERE unread != 0 AND archived = 0 AND muted_until <= ?
		AND last_ts * 1000 <= ?`, time.Now().Unix(), ms)
	if err != nil {
		return nil
	}
	defer rows.Close()
	var chats []string
	for rows.Next() {
		var jid string
		if rows.Scan(&jid) == nil && !isChannel(jid) {
			chats = append(chats, jid)
		}
	}
	return chats
}
