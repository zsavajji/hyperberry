package main

import (
	"database/sql"
	"errors"
	"fmt"

	_ "github.com/mattn/go-sqlite3"
)

// These numbers are stored in chats.db and read by the UI: never renumber, only append.
const (
	chatUser = iota
	chatGroup
	chatBroadcast
	chatNewsletter
)

const (
	msgText = iota
	msgPhoto
	msgVideo
	msgVoice
	msgDoc
	msgSticker
	msgService
	msgOther
	msgAudio // audio that isn't a voice note
	msgLocation
	msgContact
	msgPoll
	msgEvent
	msgNotice // a service line the UI words: text is a code (noticeWords)
	msgInvite
)

const (
	stateSending = iota
	stateSent
	stateDelivered
	stateRead
	stateFailed
)

// chats.db is the only copy of the history: never edit a shipped step, only append.
// Element i takes PRAGMA user_version from i to i+1. Times (last_ts, ts) are unix seconds.
var migrations = []string{
	`CREATE TABLE chats(
  jid TEXT PRIMARY KEY,
  kind INTEGER NOT NULL,
  name TEXT,
  photo TEXT,
  last_ts INTEGER, last_preview TEXT, last_out INTEGER, last_state INTEGER,
  unread INTEGER NOT NULL DEFAULT 0,
  muted_until INTEGER NOT NULL DEFAULT 0,
  pinned INTEGER NOT NULL DEFAULT 0,
  archived INTEGER NOT NULL DEFAULT 0);
CREATE TABLE messages(
  chat TEXT NOT NULL, id TEXT NOT NULL,
  ts INTEGER NOT NULL,
  out INTEGER NOT NULL, state INTEGER NOT NULL,
  sender TEXT, sender_name TEXT,
  kind INTEGER NOT NULL, text TEXT,
  quote_id TEXT, quote_preview TEXT,
  edited INTEGER NOT NULL DEFAULT 0,
  deleted INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY(chat, id));
CREATE INDEX messages_by_time ON messages(chat, ts);`,
	// media_state: 0 none, 1 on the server, 2 here as voice/<id>.ogg, 3 the download failed.
	// media is the download details as JSON. played: ours, they played it; theirs, we did.
	`ALTER TABLE messages ADD COLUMN duration INTEGER;
ALTER TABLE messages ADD COLUMN waveform BLOB;
ALTER TABLE messages ADD COLUMN media TEXT;
ALTER TABLE messages ADD COLUMN media_state INTEGER NOT NULL DEFAULT 0;
ALTER TABLE messages ADD COLUMN played INTEGER NOT NULL DEFAULT 0;`,
	// thumb is a JPEG. path is the downloaded file.
	`ALTER TABLE messages ADD COLUMN thumb BLOB;
ALTER TABLE messages ADD COLUMN width INTEGER;
ALTER TABLE messages ADD COLUMN height INTEGER;
ALTER TABLE messages ADD COLUMN size INTEGER;
ALTER TABLE messages ADD COLUMN path TEXT;`,
	// One row per reactor and message; a removal deletes the row. sender is as messages.sender
	// (the chat's key in a 1:1), '' for us. Plain tables only: the UI's SQLite is Qt 4.8's.
	`CREATE TABLE reactions(
  chat TEXT NOT NULL, msg TEXT NOT NULL,
  sender TEXT NOT NULL,
  sender_name TEXT,
  emoji TEXT NOT NULL,
  ts INTEGER NOT NULL,
  PRIMARY KEY(chat, msg, sender));`,
	// extra is each kind's details as JSON, NULL when none. poll_votes is keyed as reactions;
	// options is the chosen indices joined by "," ("0,2"); an empty vote deletes the row.
	`ALTER TABLE messages ADD COLUMN extra TEXT;
CREATE TABLE poll_votes(
  chat TEXT NOT NULL, msg TEXT NOT NULL,
  sender TEXT NOT NULL,
  sender_name TEXT,
  options TEXT NOT NULL,
  ts INTEGER NOT NULL,
  PRIMARY KEY(chat, msg, sender));`,
	// The Calls tab lists call rows (kind 13, id call-<call id>) across chats.
	`CREATE INDEX messages_by_kind ON messages(kind, ts);`,
	// Stories live apart from messages so status@broadcast is no chat. poster is the poster's chat
	// key; kind is a messages.kind; extra is a text story's colours and font as JSON. A story lives 24 h.
	`CREATE TABLE stories(
  poster TEXT NOT NULL, id TEXT NOT NULL,
  ts INTEGER NOT NULL,
  name TEXT,
  kind INTEGER NOT NULL, text TEXT,
  duration INTEGER, width INTEGER, height INTEGER, size INTEGER,
  thumb BLOB, media TEXT, media_state INTEGER NOT NULL DEFAULT 0,
  path TEXT,
  extra TEXT,
  seen INTEGER NOT NULL DEFAULT 0,
  PRIMARY KEY(poster, id));
CREATE INDEX stories_by_time ON stories(ts);`,
	// One row per story of ours (stories.poster = 'me') and viewer, from their read receipt; viewer is
	// a chats.jid. The rows are deleted with their story.
	`CREATE TABLE story_views(
  id TEXT NOT NULL, viewer TEXT NOT NULL,
  name TEXT,
  ts INTEGER NOT NULL,
  PRIMARY KEY(id, viewer));`,
	// The UI never reads engine_state. appstate_resync makes an existing link fetch the full app state
	// once more; a fresh link gets it with its first sync.
	`CREATE TABLE engine_state(key TEXT PRIMARY KEY, value INTEGER NOT NULL);
INSERT INTO engine_state SELECT 'appstate_resync', 1 WHERE EXISTS (SELECT 1 FROM chats);`,
	// Mirrors the phone's UserStatusMute; poster is as stories.poster.
	`CREATE TABLE story_muted(poster TEXT PRIMARY KEY);`,
	// ponytail: the Starred page scans messages for starred = 1 unindexed; add an index if that gets slow.
	`ALTER TABLE messages ADD COLUMN starred INTEGER NOT NULL DEFAULT 0;`,
	// tr is '' when there is nothing to show, NULL when not asked; tr_from '' is unknown. An edit
	// clears all three. chats.translate '' is off.
	`ALTER TABLE messages ADD COLUMN tr TEXT;
ALTER TABLE messages ADD COLUMN tr_lang TEXT;
ALTER TABLE messages ADD COLUMN tr_from TEXT;
ALTER TABLE chats ADD COLUMN translate TEXT NOT NULL DEFAULT '';`,
	// sticker is the base64 plaintext SHA-256 of the file, the key app-state favourites use; the
	// appstate_resync fetches favourites set earlier.
	`ALTER TABLE messages ADD COLUMN sticker TEXT;
UPDATE messages SET sticker = json_extract(media, '$.fileSha256') WHERE kind = 5 AND media IS NOT NULL;
CREATE INDEX messages_sticker ON messages(sticker);
CREATE TABLE sticker_faves(hash TEXT PRIMARY KEY, media TEXT NOT NULL, width INTEGER, height INTEGER, ts INTEGER NOT NULL);
INSERT OR REPLACE INTO engine_state SELECT 'appstate_resync', 1 WHERE EXISTS (SELECT 1 FROM chats);`,
	// One row per message of ours and person, keyed as reactions; the times are WhatsApp's, NULL until that receipt comes.
	`CREATE TABLE receipts(
  chat TEXT NOT NULL, msg TEXT NOT NULL,
  sender TEXT NOT NULL,
  sender_name TEXT,
  delivered INTEGER, read INTEGER, played INTEGER,
  PRIMARY KEY(chat, msg, sender));`,
}

// openChats opens chats.db in WAL mode and migrates it to the newest schema.
func openChats(path string) (*sql.DB, error) {
	db, err := sql.Open("sqlite3", "file:"+path+"?_journal_mode=WAL&_busy_timeout=5000&_txlock=immediate")
	if err != nil {
		return nil, err
	}
	// ponytail: one connection serialises reads and writes; add a read pool if reads wait on writes.
	db.SetMaxOpenConns(1)
	if err := migrate(db); err != nil {
		db.Close()
		return nil, err
	}
	return db, nil
}

func migrate(db *sql.DB) error {
	var v int
	if err := db.QueryRow("PRAGMA user_version").Scan(&v); err != nil {
		return err
	}
	if v > len(migrations) {
		return errors.New("chats.db is from a newer HyperBerry")
	}
	for ; v < len(migrations); v++ {
		tx, err := db.Begin()
		if err != nil {
			return err
		}
		if _, err := tx.Exec(migrations[v]); err != nil {
			tx.Rollback()
			return fmt.Errorf("chats.db step %d: %w", v+1, err)
		}
		if _, err := tx.Exec(fmt.Sprintf("PRAGMA user_version = %d", v+1)); err != nil {
			tx.Rollback()
			return err
		}
		if err := tx.Commit(); err != nil {
			return err
		}
	}
	return nil
}
