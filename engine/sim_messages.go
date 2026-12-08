package main

import (
	"encoding/json"
	"errors"
	"fmt"
	"strings"
	"time"

	"github.com/polymorfa/hypermeow/types"
)

func (s *Sim) handleMsg(req json.RawMessage) (any, error) {
	var r struct {
		N    int
		Text string
	}
	json.Unmarshal(req, &r)
	if err := s.ready(); err != nil {
		return nil, err
	}
	if r.N < 0 || r.N >= len(simChats) {
		return nil, &Error{"bad_request", fmt.Sprintf("n is 0 to %d", len(simChats)-1)}
	}
	c, now := simChats[r.N], time.Now()
	if r.Text == "" {
		r.Text = "A new message at " + now.Format("15:04:05")
	}
	s.deliver(c, now, msgRow{Kind: msgText, Text: r.Text})
	return nil, nil
}

func (s *Sim) deliver(c simChat, now time.Time, m msgRow) string {
	m.Chat, m.ID, m.TS, m.State, m.SenderName = c.jid, simID(now), now.Unix(), stateRead, c.sender
	if c.sender != "" {
		m.Sender = simMember(c.sender)
	}
	s.store.ops <- func(t *storeTx) {
		if t.insertMessage(m) {
			t.setLast(c.jid, m.TS, chatPreview(m), false, m.State)
			t.addUnread(c.jid, 1)
			t.notifyIncoming(c.jid)
		}
	}
	return m.ID
}

// A text starting with "fail" ends failed. Like the real one it blocks for the round trip.
func (s *Sim) handleSend(req json.RawMessage) (any, error) {
	var r struct {
		Chat, Text, Quote string
		Mentions          []mention
	}
	if err := json.Unmarshal(req, &r); err != nil || strings.TrimSpace(r.Text) == "" {
		return nil, &Error{"bad_request", "msg.send needs chat and non-empty text"}
	}
	jid, err := s.chat(r.Chat)
	if err != nil {
		return nil, err
	}
	id, ops := fmt.Sprintf("SIMOUT%d", time.Now().UnixNano()), s.store.ops
	extra := "" // as the real one's row: the text as typed, and the mentions that would have been sent
	if _, jids := mentionWire(r.Text, r.Mentions); len(jids) > 0 {
		extra = withMentions("", r.Mentions)
	}
	_, created := s.store.queueOutgoing(jid, r.Chat, id, r.Text, r.Quote, extra, time.Now().Unix())
	if created && chatKind(jid) == chatUser {
		name := simBookName(r.Chat)
		s.store.ops <- func(t *storeTx) { t.setName(r.Chat, name) }
	}
	ticks := simTicks // copied before the goroutine: tests restore it while one may still sleep
	time.Sleep(ticks[0])
	// The Q10 capitalises the first letter, so the match ignores case.
	if strings.HasPrefix(strings.ToLower(strings.TrimSpace(r.Text)), "fail") {
		ops <- func(t *storeTx) { t.sentAs(r.Chat, id, 0, stateFailed) }
		return nil, errors.New("simulated send failure")
	}
	ops <- func(t *storeTx) { t.sentAs(r.Chat, id, 0, stateSent) }
	go func() {
		time.Sleep(ticks[1] - ticks[0])
		ops <- func(t *storeTx) { t.setState(r.Chat, id, stateDelivered) }
		time.Sleep(ticks[2] - ticks[1])
		ops <- func(t *storeTx) { t.setState(r.Chat, id, stateRead) }
	}()
	return map[string]string{"id": id}, nil
}

func (s *Sim) handleDelete(req json.RawMessage) (any, error) {
	r, err := parseDelete(req)
	if err != nil {
		return nil, err
	}
	if _, err := s.chat(r.Chat); err != nil {
		return nil, err
	}
	rows, err := s.store.deletable(r.Chat, r.IDs, r.Everyone)
	if err != nil {
		return nil, err
	}
	for _, m := range rows {
		id := m.ID
		s.store.ops <- func(t *storeTx) {
			if r.Everyone {
				t.revokeMessage(r.Chat, id)
			} else {
				t.deleteMessage(r.Chat, id)
			}
		}
	}
	return nil, nil
}

func (s *Sim) handleEdit(req json.RawMessage) (any, error) {
	r, err := parseEdit(req)
	if err != nil {
		return nil, err
	}
	if _, err := s.chat(r.Chat); err != nil {
		return nil, err
	}
	if _, err := s.store.editable(r.Chat, r.ID); err != nil {
		return nil, err
	}
	s.store.ops <- func(t *storeTx) { t.editMessage(r.Chat, r.ID, r.Text) }
	return nil, nil
}

func (s *Sim) handleForward(req json.RawMessage) (any, error) {
	r, err := parseForward(req)
	if err != nil {
		return nil, err
	}
	jid, err := s.chat(r.To)
	if err != nil {
		return nil, err
	}
	id := fmt.Sprintf("SIMOUT%d", time.Now().UnixNano())
	_, row, err := s.store.forwardCopy(r, id, time.Now().Unix())
	if err != nil {
		return nil, err
	}
	_, created := s.store.queueRow(jid, r.To, "", row)
	if created && chatKind(jid) == chatUser {
		name := simBookName(r.To)
		s.store.ops <- func(t *storeTx) { t.setName(r.To, name) }
	}
	time.Sleep(simTicks[0])
	s.store.ops <- func(t *storeTx) { t.sentAs(r.To, id, 0, stateSent) }
	return map[string]string{"id": id}, nil
}

func (s *Sim) handleRead(req json.RawMessage) (any, error) {
	var r struct{ Chat string }
	json.Unmarshal(req, &r)
	s.log.Infof("sim: %s", req)
	if _, err := s.chat(r.Chat); err != nil {
		return nil, err
	}
	s.store.ops <- func(t *storeTx) { t.setUnread(r.Chat, 0) }
	return nil, nil
}

// Online for even chats, last seen an hour ago for odd ones, hidden for chats that aren't in
// simChats. Groups have none.
func (s *Sim) handleOpen(req json.RawMessage) (any, error) {
	var r struct{ Chat string }
	json.Unmarshal(req, &r)
	s.log.Infof("sim: %s", req)
	jid, err := s.chat(r.Chat)
	if err != nil || jid.Server == types.GroupServer {
		return nil, err
	}
	delay := simDelay
	go func() {
		time.Sleep(delay)
		online, seen := false, int64(0)
		switch i := simIndex(r.Chat); {
		case i < 0:
		case i%2 == 0:
			online = true
		default:
			seen = time.Now().Add(-time.Hour).Unix()
		}
		s.srv.Emit("presence", map[string]any{"chat": r.Chat, "online": online, "lastSeen": seen})
	}()
	return nil, nil
}

func (s *Sim) handleChatTyping(req json.RawMessage) (any, error) {
	s.log.Infof("sim: chat.typing %s", req)
	return nil, nil
}

func (s *Sim) handleTyping(req json.RawMessage) (any, error) {
	var r struct{ N int }
	json.Unmarshal(req, &r)
	if err := s.ready(); err != nil {
		return nil, err
	}
	if r.N < 0 || r.N >= len(simChats) {
		return nil, &Error{"bad_request", fmt.Sprintf("n is 0 to %d", len(simChats)-1)}
	}
	c, who := simChats[r.N], ""
	if j, _ := types.ParseJID(c.jid); j.Server == types.GroupServer {
		who = firstWord(c.sender)
	}
	typing := func(on bool) {
		s.srv.Emit("typing", map[string]any{"chat": c.jid, "who": who, "on": on, "voice": false})
	}
	typing(true)
	time.AfterFunc(simTyping, func() { typing(false) })
	return nil, nil
}
