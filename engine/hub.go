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

// The BlackBerry Hub account (step 5.7). The item MIME and the actions are written out again in
// hub_qnx.go's C and in bar-descriptor.xml: keep them in step.
const (
	hubAccount    = 1212305497 // "HBRY"
	hubMarkRead   = "com.zsavajji.hyperberry.MARKREAD"
	hubMarkUnread = "com.zsavajji.hyperberry.MARKUNREAD"
	// The Hub's own Delete, brokered by the item's MIME type. An action of ours beside it showed
	// a second Delete in the item's menu (the user, 2026-12-01).
	hubDelete = "bb.action.DELETE"
	// The Hub's date divider: Mark Prior Read sends this to the account's target with the cut-off,
	// epoch milliseconds as text ("1796104799999\n"), and leaves the walk to us.
	hubMarkPrior = "bb.action.MARKPRIORREAD"
)

// hubPace spaces the item updates of a Mark Prior Read: a burst of a few dozen UDS calls hangs
// the Hub.
var hubPace = 250 * time.Millisecond

// invocation is what the navigator delivers to the engine: a Hub item's action.
type invocation struct {
	action, mime, uri string
	data              []byte
}

// udsError is a UDS call's non-zero return: an errno, or one of UDS's own codes from 501.
type udsError int

func (e udsError) Error() string { return fmt.Sprintf("uds %d", int(e)) }

// hubDead is true for an error that means the connection to the Hub is gone: an errno (ENXIO, 6,
// after the Hub restarted) or UDS_ERROR_DISCONNECTED (502).
func hubDead(err error) bool {
	var e udsError
	return errors.As(err, &e) && (e == 502 || e > 0 && e < 500)
}

// hubItem is one chat's item in the Hub's inbox: ts in milliseconds, alert for sound, LED and
// the instant preview.
type hubItem struct {
	id, title, body string
	unread          int
	ts              int64
	alert           bool
}

// hubItemID is the UDS source id of a chat's item: the chat key in hex, so the id carries
// nothing the Hub or a shell could trip on.
func hubItemID(chat string) string { return "chat_" + hex.EncodeToString([]byte(chat)) }

// hubCallRE finds the id of a ringing call's item (hub_call.go).
var hubCallRE = regexp.MustCompile(`call_[0-9a-f]+`)

var hubChatRE = regexp.MustCompile(`(?:chat|call)_([0-9a-f]+)`)

// hubChat finds a chat's item id in s, wherever the Hub put it (the URI or the data of an
// invocation), and gives back the chat key; "" when there is none. A ringing call's item
// (call_ and the chat key in hex) opens the same chat.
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

// hubActions turns the Hub items' Mark as read and Mark as unread into chat.set, as if the UI
// had asked, and its Delete into remove: the item goes, the chat stays; with whole true
// (Settings > Notifications) into chat.delete, as the chat list's Delete. Mark Prior Read marks
// read each chat prior gives for the cut-off, one at hubPace.
func hubActions(srv *Server, in <-chan invocation, remove func(chat string), whole func() bool,
	prior func(ms int64) []string, log waLog.Logger) {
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
		if hubCallRE.MatchString(inv.uri + " " + string(inv.data)) {
			continue // the ringing call's item is no chat's state: nothing to mark or delete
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

// unreadBefore is what Mark Prior Read covers: the chats whose Hub item shows unread (not
// archived, muted or a channel) and whose last message is not newer than ms.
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
