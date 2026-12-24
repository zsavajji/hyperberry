package main

import (
	"encoding/json"
	"fmt"
	"sync"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/types"
)

// A row of ours in state sending is the queue; nothing else holds a send. Each chat's worker sends its rows oldest first,
// each rebuilt from its row alone. A lost connection leaves the row sending. Pending stories use the chat ownStory.

// sendDone: ts is the server's time; media is the upload, as mediaInfo JSON.
type sendDone struct {
	ts    int64
	media string
	took  string // where the time went, for the log
}

type attempt func(cli *whatsmeow.Client) (sendDone, error)

// The gate holds rows after a connect until the offline backlog is in: a receipt in it may say a message had gone (a poll
// sent again would get a new secret).
type outgoing struct {
	mu       sync.Mutex
	up       bool // the gate is open
	workers  map[string]bool
	inflight map[string]string             // chat -> the id its worker is attempting now
	clocks   map[string]sendClock          // by message id, until it is sent
	timer    *time.Timer                   // opens the gate offlineWait after a connect, if the backlog's end hasn't
	build    func(msgRow) (attempt, error) // tests'; nil is buildAttempt
}

var offlineWait = 10 * time.Second

// sendClock: when Send was pressed (the UI's clock is the phone's too) and when the engine had the request.
type sendClock struct{ tap, got time.Time }

func (o *outgoing) asked(id string, tapMS int64, got time.Time) {
	o.mu.Lock()
	defer o.mu.Unlock()
	if o.clocks == nil {
		o.clocks = map[string]sendClock{}
	}
	c := sendClock{tap: got, got: got}
	if tapMS > 0 {
		c.tap = time.UnixMilli(tapMS)
	}
	o.clocks[id] = c
}

// took words a finished attempt that began at start: a slow send's cause is read off the log.
func (o *outgoing) took(id string, start, now time.Time, wire string) string {
	o.mu.Lock()
	defer o.mu.Unlock()
	c, ok := o.clocks[id]
	if !ok {
		return fmt.Sprintf("%d ms (%s)", now.Sub(start).Milliseconds(), wire)
	}
	delete(o.clocks, id)
	return fmt.Sprintf("%d ms from the tap: engine had it at %d, its turn at %d (%s)", now.Sub(c.tap).Milliseconds(),
		c.got.Sub(c.tap).Milliseconds(), start.Sub(c.tap).Milliseconds(), wire)
}

func (o *outgoing) connected(open func()) {
	o.mu.Lock()
	defer o.mu.Unlock()
	if o.timer != nil {
		o.timer.Stop()
	}
	o.timer = time.AfterFunc(offlineWait, open)
}

// backlogIn stops the timer; true means it had not fired, so the caller opens the gate.
func (o *outgoing) backlogIn() bool {
	o.mu.Lock()
	defer o.mu.Unlock()
	return o.timer != nil && o.timer.Stop()
}

func (o *outgoing) shut() {
	o.mu.Lock()
	defer o.mu.Unlock()
	o.up = false
	if o.timer != nil {
		o.timer.Stop()
	}
}

// openGate: cli is the client the connect was for; once a logout has replaced it, it opens nothing.
func (s *Session) openGate(cli *whatsmeow.Client) {
	if cli != s.client() {
		return
	}
	s.out.mu.Lock()
	s.out.up = true
	s.out.mu.Unlock()
	for _, chat := range append(s.store.sendingChats(), ownStory) {
		s.kick(chat)
	}
}

func (s *Session) kick(chat string) {
	o := &s.out
	o.mu.Lock()
	defer o.mu.Unlock()
	if !o.up || o.workers[chat] {
		return
	}
	if o.workers == nil {
		o.workers, o.inflight = map[string]bool{}, map[string]string{}
	}
	o.workers[chat] = true
	go s.work(chat)
}

func (s *Session) work(chat string) {
	o := &s.out
	for {
		row, ok := s.next(chat)
		if !ok {
			return
		}
		down := s.try(chat, row)
		o.mu.Lock()
		delete(o.inflight, chat)
		if down {
			// Only connection events close the gate: closing it here could undo a reconnect that came during the attempt.
			delete(o.workers, chat)
			o.mu.Unlock()
			return
		}
		o.mu.Unlock()
	}
}

// next reads under the mutex, so a kick that comes as the worker ends starts another, and msg.cancel finds the row in
// flight or not at all.
func (s *Session) next(chat string) (row msgRow, ok bool) {
	o := &s.out
	o.mu.Lock()
	defer o.mu.Unlock()
	if o.up {
		if chat != ownStory {
			row, ok = s.store.oldestSending(chat)
		} else if p := s.store.pendingStories(time.Now().Unix()); len(p) > 0 {
			row, ok = p[0], true
		}
	}
	if !ok {
		delete(o.workers, chat)
		return msgRow{}, false
	}
	o.inflight[chat] = row.ID
	return row, true
}

// try: down means the connection was gone, which leaves the row sending. A row that can't be rebuilt fails; it never stays
// sending for good.
func (s *Session) try(chat string, row msgRow) (down bool) {
	start := time.Now()
	cli := s.client()
	if chat == ownStory {
		return s.postStory(cli, row)
	}
	build := s.buildAttempt
	if s.out.build != nil {
		build = s.out.build
	}
	attempt, err := build(row)
	if err != nil {
		s.log.Warnf("send %s %s: can't be rebuilt: %v", chat, row.ID, err)
		s.store.ops <- func(t *storeTx) {
			t.sentAs(chat, row.ID, 0, stateFailed)
			s.files().released(t, row, false)
		}
		return false
	}
	if !s.store.isSending(chat, row.ID) { // a receipt says it went after all, or msg.delete took it
		s.log.Infof("send %s %s: no longer ours and sending, left alone", chat, row.ID)
		return false
	}
	done, err := attempt(cli)
	switch {
	case err == nil:
		s.log.Infof("sent %s: %s", row.ID, s.out.took(row.ID, start, time.Now(), done.took))
		s.store.ops <- func(t *storeTx) {
			t.sentAs(chat, row.ID, done.ts, stateSent)
			if done.media != "" { // a caption edit or a forward reuses the upload
				t.exec("UPDATE messages SET media = ? WHERE chat = ? AND id = ?", done.media, chat, row.ID)
			}
			s.files().released(t, row, true)
		}
	case !cli.IsConnected():
		s.log.Infof("send %s %s: the connection is gone, it waits: %v", chat, row.ID, err)
		return true
	default:
		s.log.Warnf("send %s %s: %v", chat, row.ID, err)
		s.store.ops <- func(t *storeTx) { t.sentAs(chat, row.ID, 0, stateFailed) }
	}
	return false
}

func (st *Store) oldestSending(chat string) (row msgRow, ok bool) {
	st.runOp(func(t *storeTx) {
		var id string
		if t.tx.QueryRow(`SELECT id FROM messages WHERE chat = ? AND out = 1 AND state = ? AND deleted = 0 ORDER BY ts, rowid LIMIT 1`,
			chat, stateSending).Scan(&id) == nil {
			row, ok = t.messageByID(chat, id)
		}
	})
	return
}

func (st *Store) sendingChats() (chats []string) {
	st.runOp(func(t *storeTx) {
		rows, err := t.tx.Query(`SELECT DISTINCT chat FROM messages WHERE out = 1 AND state = ? AND deleted = 0`, stateSending)
		if err != nil {
			t.log.Warnf("sending chats: %v", err)
			return
		}
		defer rows.Close()
		for rows.Next() {
			var c string
			if rows.Scan(&c) == nil {
				chats = append(chats, c)
			}
		}
	})
	return
}

func validID(id string) bool {
	if id == "" || len(id) > 64 {
		return false
	}
	for _, c := range id {
		if (c < '0' || c > '9') && (c < 'A' || c > 'Z') {
			return false
		}
	}
	return true
}

// beginSend: dup means our row with that id is already in the chat (the UI's outbox repeats a send after a crash), so
// nothing is inserted or sent again.
func (s *Session) beginSend(chat, given string) (cli *whatsmeow.Client, jid types.JID, id string, dup bool, err error) {
	if cli, jid, err = s.linked(chat); err != nil {
		return
	}
	if given == "" {
		id = cli.GenerateMessageID()
	} else if id = given; !validID(id) {
		err = &Error{"bad_request", "id is 1 to 64 of 0-9 and A-Z"}
	} else {
		_, dup = s.store.row(chat, id)
	}
	return
}

func sendReply(cli *whatsmeow.Client, id string) map[string]string {
	if !cli.IsConnected() {
		return map[string]string{"id": id, "queued": "true"}
	}
	return map[string]string{"id": id}
}

// handleCancel holds out.mu across the check and the delete, against the worker's next: a row is cancelled or sent, not both.
func (s *Session) handleCancel(req json.RawMessage) (any, error) {
	var r struct{ Chat, ID string }
	if err := json.Unmarshal(req, &r); err != nil || r.Chat == "" || r.ID == "" {
		return nil, &Error{"bad_request", "msg.cancel needs chat and id"}
	}
	s.out.mu.Lock()
	defer s.out.mu.Unlock()
	if s.out.inflight[r.Chat] == r.ID {
		return nil, &Error{"in_flight", "it is being sent now"}
	}
	m, ok := s.store.row(r.Chat, r.ID)
	switch {
	case !ok:
		return nil, &Error{"not_found", "no such message"}
	case !m.Out || m.State != stateSending:
		return nil, &Error{"not_sending", "only a message of ours that is still sending can be cancelled"}
	}
	if err := s.store.runOp(func(t *storeTx) { t.deleteMessage(r.Chat, r.ID) }); err != nil {
		return nil, err
	}
	return map[string]string{}, nil
}

func (t *storeTx) resend(chat, id string) bool {
	if t.exec("UPDATE messages SET state = ? WHERE chat = ? AND id = ? AND out = 1 AND state = ?", stateSending, chat, id, stateFailed) == 0 {
		return false
	}
	t.changed(chat, id)
	t.syncLast(chat, id)
	return true
}

func (s *Session) handleRetry(req json.RawMessage) (any, error) {
	var r struct{ Chat, ID string }
	if err := json.Unmarshal(req, &r); err != nil || r.Chat == "" || r.ID == "" {
		return nil, &Error{"bad_request", "msg.retry needs chat and id"}
	}
	cli, _, err := s.linked(r.Chat)
	if err != nil {
		return nil, err
	}
	m, ok := s.store.row(r.Chat, r.ID)
	switch {
	case !ok:
		return nil, &Error{"not_found", "no such message"}
	case !m.Out || m.State != stateFailed || m.Deleted:
		return nil, &Error{"not_failed", "only a message of ours that failed can be sent again"}
	}
	if _, err := s.buildAttempt(m); err != nil {
		return nil, &Error{"cannot_retry", err.Error()}
	}
	var back bool
	if err := s.store.runOp(func(t *storeTx) { back = t.resend(r.Chat, r.ID) }); err != nil || !back {
		return nil, &Error{"not_failed", "only a message of ours that failed can be sent again"}
	}
	s.kick(r.Chat)
	return sendReply(cli, r.ID), nil
}
