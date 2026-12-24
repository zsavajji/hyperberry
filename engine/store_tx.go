package main

import (
	"database/sql"
	"sort"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

type storeTx struct {
	st      *Store // nil in tests of single writes
	notes   map[string]note
	tx      *sql.Tx
	log     waLog.Logger
	chats   map[string]bool
	msgs    map[string]map[string]bool // chat -> ids
	wipe    bool                       // clear ran: wipe after the commit
	now     bool                       // commit without waiting out batchTime
	after   []func()
	stories bool
	views   bool
	stmts   map[string]*sql.Stmt
}

// run runs one op; a failing or panicking op doesn't stop the batch.
func (t *storeTx) run(op func(*storeTx)) {
	defer func() {
		if r := recover(); r != nil {
			t.log.Warnf("store op panicked: %v", r)
		}
	}()
	op(t)
}

// exec prepares a statement once per transaction, which closes it: a history sync runs the same insert thousands of times.
func (t *storeTx) exec(q string, args ...any) int64 {
	s := t.stmts[q]
	if s == nil {
		var err error
		if s, err = t.tx.Prepare(q); err != nil {
			t.log.Warnf("store: %v", err)
			return 0
		}
		if t.stmts == nil {
			t.stmts = map[string]*sql.Stmt{}
		}
		t.stmts[q] = s
	}
	res, err := s.Exec(args...)
	if err != nil {
		t.log.Warnf("store: %v", err)
		return 0
	}
	n, _ := res.RowsAffected()
	return n
}

func (t *storeTx) touch(jid, q string, args ...any) bool {
	if t.exec(q, append(args, jid)...) > 0 {
		t.chats[jid] = true
		return true
	}
	return false
}

func (t *storeTx) stateInt(key string) (v int) {
	t.tx.QueryRow("SELECT value FROM engine_state WHERE key = ?", key).Scan(&v)
	return v
}

func (t *storeTx) setStateInt(key string, v int) {
	t.exec("INSERT OR REPLACE INTO engine_state(key, value) VALUES(?, ?)", key, v)
}

func (t *storeTx) hasChat(jid string) bool {
	var one int
	return t.tx.QueryRow("SELECT 1 FROM chats WHERE jid = ?", jid).Scan(&one) == nil
}

func (t *storeTx) ensureChat(jid string, kind int) {
	if t.exec("INSERT OR IGNORE INTO chats(jid, kind) VALUES(?, ?)", jid, kind) > 0 {
		t.chats[jid] = true
	}
}

func (t *storeTx) setName(jid, name string) {
	if name != "" {
		t.touch(jid, "UPDATE chats SET name = ?1 WHERE name IS NOT ?1 AND jid = ?2", name)
	}
}

// stampChat gives a chat with no time one, so it is listed with no preview and dropEmptyGroups keeps it.
func (t *storeTx) stampChat(jid string, ts int64) {
	if ts > 0 {
		t.touch(jid, "UPDATE chats SET last_ts = ? WHERE last_ts IS NULL AND jid = ?", ts)
	}
}

// setLast never moves the chat's last message backwards.
func (t *storeTx) setLast(jid string, ts int64, preview string, out bool, state int) {
	t.touch(jid, `UPDATE chats SET last_ts = ?1, last_preview = ?2, last_out = ?3, last_state = ?4
WHERE (last_ts IS NULL OR last_ts <= ?1) AND jid = ?5`, ts, preview, out, state)
}

func (t *storeTx) setFlags(jid string, unread int, mutedUntil int64, pinned, archived bool) {
	t.touch(jid, "UPDATE chats SET unread = ?, muted_until = ?, pinned = ?, archived = ? WHERE jid = ?",
		unread, mutedUntil, pinned, archived)
}

func (t *storeTx) addUnread(jid string, n int) {
	t.touch(jid, "UPDATE chats SET unread = MAX(unread, 0) + ? WHERE jid = ?", n)
}

func (t *storeTx) setMuted(jid string, until int64) {
	if t.touch(jid, "UPDATE chats SET muted_until = ?1 WHERE muted_until != ?1 AND jid = ?2", until) {
		t.hubItem(jid, false, false)
	}
}

func (t *storeTx) setPinned(jid string, v bool) {
	t.touch(jid, "UPDATE chats SET pinned = ?1 WHERE pinned != ?1 AND jid = ?2", v)
}

func (t *storeTx) setArchived(jid string, v bool) {
	if t.touch(jid, "UPDATE chats SET archived = ?1 WHERE archived != ?1 AND jid = ?2", v) {
		var unread int
		t.tx.QueryRow("SELECT unread FROM chats WHERE jid = ?", jid).Scan(&unread)
		t.hubItem(jid, !v && unread != 0, false)
	}
}

// insertMessage is INSERT OR IGNORE since history and live can deliver the same message.
func (t *storeTx) insertMessage(m msgRow) bool {
	if t.exec(`INSERT OR IGNORE INTO messages(chat, id, ts, out, state, sender, sender_name, kind, text,
quote_id, quote_preview, edited, deleted, duration, waveform, media, media_state, played,
thumb, width, height, size, path, extra, sticker)
VALUES(?, ?, ?, ?, ?, NULLIF(?, ''), NULLIF(?, ''), ?, NULLIF(?, ''), NULLIF(?, ''), NULLIF(?, ''), ?, ?,
NULLIF(?, 0), ?, NULLIF(?, ''), ?, ?, ?, NULLIF(?, 0), NULLIF(?, 0), NULLIF(?, 0), NULLIF(?, ''), NULLIF(?, ''), NULLIF(?, ''))`,
		m.Chat, m.ID, m.TS, m.Out, m.State, m.Sender, m.SenderName, m.Kind, m.Text,
		m.QuoteID, m.QuotePreview, m.Edited, m.Deleted,
		m.Duration, blob(m.Waveform), m.Media, m.MediaState, m.Played,
		blob(m.Thumb), m.Width, m.Height, m.Size, m.Path, m.Extra, m.Sticker) == 0 {
		return false
	}
	t.changed(m.Chat, m.ID)
	return true
}

func (t *storeTx) changed(chat, id string) {
	if t.msgs[chat] == nil {
		t.msgs[chat] = map[string]bool{}
	}
	t.msgs[chat][id] = true
}

func (t *storeTx) editMessage(chat, id, text string) {
	if t.exec("UPDATE messages SET text = ?, edited = 1, tr = NULL, tr_lang = NULL, tr_from = NULL WHERE chat = ? AND id = ?", text, chat, id) > 0 {
		t.changed(chat, id)
		t.refreshLast(chat, id, false)
	}
}

func (t *storeTx) revokeMessage(chat, id string) {
	if t.exec("UPDATE messages SET deleted = 1, text = NULL WHERE chat = ? AND id = ?", chat, id) > 0 {
		t.changed(chat, id)
		t.exec("DELETE FROM reactions WHERE chat = ? AND msg = ?", chat, id)
		t.exec("DELETE FROM poll_votes WHERE chat = ? AND msg = ?", chat, id)
		t.exec("DELETE FROM receipts WHERE chat = ? AND msg = ?", chat, id)
		t.refreshLast(chat, id, true)
	}
}

func (t *storeTx) refreshLast(chat, id string, revoked bool) {
	var newest string
	err := t.tx.QueryRow("SELECT id FROM messages WHERE chat = ? ORDER BY ts DESC, rowid DESC LIMIT 1", chat).Scan(&newest)
	if err != nil || newest != id {
		return
	}
	r := msgRow{Chat: chat, ID: id}
	var text, name sql.NullString
	if t.tx.QueryRow("SELECT ts, out, state, kind, text, sender_name, COALESCE(duration, 0) FROM messages WHERE chat = ? AND id = ?",
		chat, id).Scan(&r.TS, &r.Out, &r.State, &r.Kind, &text, &name, &r.Duration) != nil {
		return
	}
	r.Text, r.SenderName = text.String, name.String
	p := chatPreview(r)
	if revoked {
		p = word("This message was deleted")
	}
	t.chats[chat] = true
	t.exec("UPDATE chats SET last_preview = ? WHERE jid = ?", p, chat)
}

func (t *storeTx) emit(srv *Server) {
	if len(t.chats) > 0 {
		srv.Emit("chats", map[string]any{"jids": keys(t.chats)})
	}
	chats := make([]string, 0, len(t.msgs))
	for c := range t.msgs {
		chats = append(chats, c)
	}
	sort.Strings(chats)
	for _, c := range chats {
		srv.Emit("msgs", map[string]any{"chat": c, "ids": keys(t.msgs[c])})
	}
	if t.stories {
		srv.Emit("stories", map[string]any{})
	}
	if t.views {
		srv.Emit("storyviews", map[string]any{})
	}
}

func keys(m map[string]bool) []string {
	s := make([]string, 0, len(m))
	for k := range m {
		s = append(s, k)
	}
	sort.Strings(s)
	return s
}
