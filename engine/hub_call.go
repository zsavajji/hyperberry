package main

import (
	"encoding/hex"
	"fmt"
	"strings"
)

// callItemID is apart from the chat's own item, which a missed call later updates.
func callItemID(chat string) string { return "call_" + hex.EncodeToString([]byte(chat)) }

// callRing's item isn't kept in hub.json: it lasts as long as the ringing.
// ponytail: an engine that dies while ringing leaves the item until the account goes at the next unlink.
func (n *Notifier) callRing(chat, title string, ts int64, group, alert bool) {
	n.queue(func() {
		n.ensureAccount()
		if !n.acct {
			return
		}
		if title == "" {
			title, _, _ = strings.Cut(chat, "@")
		}
		if title == "" {
			title = "Unknown"
		}
		text := word("Incoming voice call")
		if group {
			text = word("Incoming group voice call")
		}
		it := hubItem{callItemID(chat), title, text, 1, ts * 1000, alert}
		// The Hub may still hold one from a call that ended while the Hub was away: update then.
		err := n.item(it, true)
		if err != nil {
			err = n.item(it, false)
		}
		if err != nil {
			n.log.Warnf("hub: call item %s: %v", chat, err)
			return
		}
		n.log.Infof("hub: ringing %s, alert=%v", chat, alert)
	}, "the call item")
}

func (n *Notifier) callEnd(chat string) {
	n.queue(func() {
		if !n.opened() {
			return
		}
		if err := n.remove(callItemID(chat)); err != nil {
			n.log.Debugf("hub: remove call item %s: %v", chat, err) // normally it was never added
		}
	}, "the call item's removal")
}

// loggedCall is a call that is over, an item of its own in the Hub. hub.json keeps them, oldest first: an update needs all of it.
type loggedCall struct {
	ID     string `json:"id"`
	Title  string `json:"title"`
	Body   string `json:"body"`
	TS     int64  `json:"ts"` // ms
	Unread int    `json:"unread"`
}

func (c loggedCall) item(alert bool) hubItem {
	return hubItem{c.ID, c.Title, c.Body, c.Unread, c.TS, alert}
}

// hubCallsKept: the oldest leave the Hub past this.
const hubCallsKept = 30

// loggedCallID starts as the ringing item's does, so a tap finds the chat in both.
func loggedCallID(chat, call string) string {
	return callItemID(chat) + "_" + hex.EncodeToString([]byte(call))
}

// callText is a finished call in the Hub. secs <= 0 is a call that never connected.
func callText(video, out, missed bool, secs int) string {
	kind := " voice call"
	if video {
		kind = " video call"
	}
	switch {
	case missed:
		return word("Missed" + kind)
	case out:
		kind = word("Outgoing" + kind)
	default:
		kind = word("Incoming" + kind)
	}
	if secs <= 0 {
		return kind
	}
	if secs >= 3600 {
		return fmt.Sprintf("%s, %d:%02d:%02d", kind, secs/3600, secs/60%60, secs%60)
	}
	return fmt.Sprintf("%s, %d:%02d", kind, secs/60, secs%60)
}

func (n *Notifier) callLogged(c loggedCall, alert bool) {
	n.queue(func() {
		n.ensureAccount()
		if !n.acct {
			return
		}
		if err := n.item(c.item(alert), true); err != nil {
			n.log.Warnf("hub: call %s: %v", c.ID, err)
			return
		}
		n.calls = append(n.calls, c)
		for len(n.calls) > hubCallsKept {
			if err := n.remove(n.calls[0].ID); err != nil {
				n.log.Debugf("hub: remove call %s: %v", n.calls[0].ID, err)
			}
			n.calls = n.calls[1:]
		}
		n.save()
		n.log.Infof("hub: call added, alert=%v", alert)
	}, "a call")
}

// setCalls marks the calls whose id fits read (0) or unread (1).
func (n *Notifier) setCalls(fits func(id string) bool, unread int) {
	changed := false
	for i, c := range n.calls {
		if c.Unread == unread || !fits(c.ID) || !n.opened() {
			continue
		}
		c.Unread = unread
		if err := n.item(c.item(false), false); err != nil {
			n.log.Warnf("hub: call %s: %v", c.ID, err)
			if n.lost.Load() {
				return // n.calls is empty now
			}
			continue
		}
		n.calls[i], changed = c, true
	}
	if changed {
		n.save()
	}
}

func (n *Notifier) dropCalls(fits func(id string) bool) {
	var left []loggedCall
	for _, c := range n.calls {
		if !fits(c.ID) {
			left = append(left, c)
		} else if n.opened() {
			if err := n.remove(c.ID); err != nil {
				n.log.Warnf("hub: remove call %s: %v", c.ID, err)
			}
		}
	}
	if len(left) != len(n.calls) {
		n.calls = left
		n.save()
	}
}

// callsOf fits the calls of a chat, not the ringing item.
func callsOf(chat string) func(string) bool {
	return func(id string) bool { return strings.HasPrefix(id, callItemID(chat)+"_") }
}

// callAction does what the Hub's menu asked of one call's item; the ringing call's is not in the list and stays.
func (n *Notifier) callAction(action, id string) {
	n.queue(func() {
		one := func(s string) bool { return s == id }
		switch action {
		case hubDelete:
			n.dropCalls(one)
		case hubMarkRead:
			n.setCalls(one, 0)
		case hubMarkUnread:
			n.setCalls(one, 1)
		}
	}, "a call's action")
}
