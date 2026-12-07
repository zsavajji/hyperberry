package main

import (
	"context"
	"database/sql"
	"encoding/json"
	"errors"
	"os"
	"path/filepath"
	"sync"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/proto/waE2E"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
)

// Stories: WhatsApp's status posts, kept in their own table so that status@broadcast is no chat in the list,
// with no unread count and no alert.

const storyLife = 24 * 60 * 60

// ownStory is the poster key of our own stories: we have no chat with ourselves to name.
// Our own are born seen and never get a read receipt.
const ownStory = "me"

// ponytail: a history sync's status conversation is skipped, so a fresh link shows only what arrives after it; ingest it there if missed.
func (st *Store) story(ctx context.Context, t *storeTx, cli *whatsmeow.Client, e *events.Message) {
	own := e.Info.IsFromMe
	poster := ownStory
	if !own {
		poster = chatKey(ctx, t, cli.Store.LIDs, e.Info.Sender, e.Info.SenderAlt)
	}
	m := flatten(e.Message)
	st.log.Infof("status message %s from %s: %s", e.Info.ID, poster, fieldNames(m))
	if pm := m.GetProtocolMessage(); pm != nil {
		if pm.GetType() == waE2E.ProtocolMessage_REVOKE {
			t.deleteStory(poster, pm.GetKey().GetID())
		}
		return
	}
	if rm := m.GetReactionMessage(); rm != nil {
		st.storyReaction(ctx, t, cli, e, rm)
		return
	}
	row, ok := rowFromMessage(poster, e, "")
	if !ok || row.Kind != msgText && row.Kind != msgPhoto && row.Kind != msgVideo {
		st.log.Infof("status message %s: not kept, nothing to show or a kind that is no story", e.Info.ID)
		return
	}
	now := time.Now().Unix()
	if now-row.TS >= storyLife {
		st.log.Infof("status message %s: not kept, %d h old", e.Info.ID, (now-row.TS)/3600)
		return
	}
	if !own {
		row.SenderName = resolveName(ctx, cli, e.Info.Sender, e.Info.SenderAlt, e.Info.PushName)
	}
	if row.Kind == msgText { // the post is its colours: a link preview's thumbnail is not a picture of it
		x := map[string]any{}
		tx := m.GetExtendedTextMessage()
		keep(x, "bg", tx.GetBackgroundArgb())
		keep(x, "fg", tx.GetTextArgb())
		keep(x, "font", int(tx.GetFont()))
		row.Extra, row.Thumb = "", nil
		if b, err := json.Marshal(x); err == nil && len(x) > 0 {
			row.Extra = string(b)
		}
	}
	if t.insertStory(row, own) {
		t.expireStories(now)
		// A photo comes at once, for its tile; a video waits for story.get. Never in the writer: it is a network call.
		if row.Kind == msgPhoto && row.MediaState == 1 && !st.holdLive(row) {
			go st.liveStory(cli, row)
		}
	}
}

// INSERT OR IGNORE: the same post can arrive twice. s has Chat the poster's key, SenderName their name and
// Path the file when it is here (our own post). It reports whether the story was new.
func (t *storeTx) insertStory(s msgRow, seen bool) bool {
	if t.exec(`INSERT OR IGNORE INTO stories(poster, id, ts, name, kind, text, duration, width, height, size,
thumb, media, media_state, path, extra, seen)
VALUES(?, ?, ?, NULLIF(?, ''), ?, NULLIF(?, ''), NULLIF(?, 0), NULLIF(?, 0), NULLIF(?, 0), NULLIF(?, 0),
?, NULLIF(?, ''), ?, NULLIF(?, ''), NULLIF(?, ''), ?)`,
		s.Chat, s.ID, s.TS, s.SenderName, s.Kind, s.Text, s.Duration, s.Width, s.Height, s.Size,
		blob(s.Thumb), s.Media, s.MediaState, s.Path, s.Extra, seen) == 0 {
		return false
	}
	t.stories = true
	return true
}

func (t *storeTx) deleteStory(poster, id string) {
	t.dropStoryFiles("poster = ? AND id = ?", poster, id)
	if t.exec("DELETE FROM stories WHERE poster = ? AND id = ?", poster, id) > 0 {
		t.stories = true
	}
	t.dropStoryViews()
}

func (t *storeTx) dropStoryViews() {
	t.exec("DELETE FROM story_views WHERE id NOT IN (SELECT id FROM stories WHERE poster = ?)", ownStory)
}

// expireStories drops the stories 24 hours old, with their files. The UI hides them by their time as well.
func (t *storeTx) expireStories(now int64) {
	t.dropStoryFiles("ts <= ?", now-storyLife)
	if t.exec("DELETE FROM stories WHERE ts <= ?", now-storyLife) > 0 {
		t.stories = true
	}
	t.dropStoryViews()
}

func (t *storeTx) dropStoryFiles(where string, args ...any) {
	rows, err := t.tx.Query("SELECT path FROM stories WHERE path IS NOT NULL AND "+where, args...)
	if err != nil {
		t.log.Warnf("story files: %v", err)
		return
	}
	var paths []string
	for rows.Next() {
		var p string
		if rows.Scan(&p) == nil {
			paths = append(paths, p)
		}
	}
	rows.Close()
	for _, p := range paths {
		os.Remove(p)
	}
}

func (t *storeTx) storyByID(poster, id string) (msgRow, bool) {
	r := msgRow{Chat: poster, ID: id}
	var media, path sql.NullString
	if t.tx.QueryRow("SELECT kind, media, media_state, path FROM stories WHERE poster = ? AND id = ?",
		poster, id).Scan(&r.Kind, &media, &r.MediaState, &path) != nil {
		return msgRow{}, false
	}
	r.Media, r.Path = media.String, path.String
	return r, true
}

// setStoryFile records a download's end: media_state 2 and the path, or 3. It reports whether the story was still there (it may have expired meanwhile).
func (t *storeTx) setStoryFile(poster, id string, state int, path string) bool {
	if t.exec("UPDATE stories SET media_state = ?, path = COALESCE(NULLIF(?, ''), path) WHERE poster = ? AND id = ?",
		state, path, poster, id) > 0 {
		t.stories = true
		return true
	}
	return false
}

func (st *Store) storyRow(poster, id string) (msgRow, bool) {
	type got struct {
		r  msgRow
		ok bool
	}
	c := make(chan got, 1)
	st.ops <- func(t *storeTx) {
		r, ok := t.storyByID(poster, id)
		c <- got{r, ok}
	}
	g := <-c
	return g.r, g.ok
}

// storyTarget is data/stories/<id>.jpg for a photo, <id>.<ext> from the mimetype for a video. Not Downloads: stories are temporary.
func storyTarget(dir string, row msgRow, mimeType string) string {
	ext := ".jpg"
	if row.Kind == msgVideo {
		ext = mediaExt(mimeType, msgVideo)
	}
	return filepath.Join(dir, "stories", row.ID+ext)
}

// fetchStory is fetchMedia for a story; one download at a time, so a tap during the live photo's download waits and finds the file.
func (st *Store) fetchStory(dir string, row msgRow, get func(f *os.File) (string, error)) (string, error) {
	mu, _ := st.dl.LoadOrStore("story/"+row.Chat+"/"+row.ID, new(sync.Mutex))
	mu.(*sync.Mutex).Lock()
	defer mu.(*sync.Mutex).Unlock()
	cur, ok := st.storyRow(row.Chat, row.ID)
	if !ok {
		return "", errors.New("the story is gone")
	}
	if p := mediaHere(dir, cur); p != "" {
		return p, nil
	}
	tmp := filepath.Join(dir, "stories", row.ID+".tmp")
	path, err := downloadTo(tmp, get, func(mimeType string) string { return storyTarget(dir, row, mimeType) })
	state := 2
	if err != nil {
		state, path = 3, ""
	}
	st.ops <- func(t *storeTx) {
		if !t.setStoryFile(row.Chat, row.ID, state, path) && path != "" {
			os.Remove(path) // it expired or was deleted while it downloaded
		}
	}
	// The reply is what tells the UI to read the row, which has to say where the file is by then: wait for the commit.
	committed := make(chan struct{})
	st.afterCommit(func() { close(committed) })
	<-committed
	return path, err
}

func (st *Store) downloadStory(ctx context.Context, cli *whatsmeow.Client, dir string, row msgRow) (string, error) {
	dir, err := filepath.Abs(dir)
	if err != nil {
		return "", err
	}
	return st.fetchStory(dir, row, func(f *os.File) (string, error) {
		var info mediaInfo
		if err := json.Unmarshal([]byte(row.Media), &info); err != nil {
			return "", err
		}
		return info.Mimetype, cli.DownloadToFile(ctx, info.message(row.Kind), f)
	})
}

func (st *Store) liveStory(cli *whatsmeow.Client, row msgRow) {
	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	if _, err := st.downloadStory(ctx, cli, st.srv.dir, row); err != nil {
		st.log.Warnf("story %s: %v", row.ID, err)
	}
}

type storyReq struct{ Poster, ID string }

func (s *Session) linkedClient() (*whatsmeow.Client, error) {
	cli := s.client()
	if cli.Store.ID == nil {
		return nil, &Error{"unlinked", "link this device first"}
	}
	return cli, nil
}

func parseStoryReq(req json.RawMessage, cmd string) (storyReq, error) {
	var r storyReq
	if err := json.Unmarshal(req, &r); err != nil || r.Poster == "" || r.ID == "" {
		return r, &Error{"bad_request", cmd + " needs poster and id"}
	}
	return r, nil
}

func (st *Store) storyGet(dir string, r storyReq, fetch func(msgRow) (string, error)) (any, error) {
	row, ok := st.storyRow(r.Poster, r.ID)
	if !ok || row.MediaState == 0 {
		return nil, &Error{"not_found", "no such story media"}
	}
	dir, err := filepath.Abs(dir)
	if err != nil {
		return nil, err
	}
	p := mediaHere(dir, row)
	if p == "" {
		if p, err = fetch(row); err != nil {
			return nil, &Error{"download_failed", err.Error()}
		}
	}
	return map[string]string{"path": p}, nil
}

func (s *Session) handleStoryGet(req json.RawMessage) (any, error) {
	r, err := parseStoryReq(req, "story.get")
	if err != nil {
		return nil, err
	}
	cli, err := s.linkedClient() // the download needs no JID: our own stories have none
	if err != nil {
		return nil, err
	}
	fetch := func(row msgRow) (string, error) {
		ctx, cancel := context.WithTimeout(context.Background(), mediaTimeout)
		defer cancel()
		return s.store.downloadStory(ctx, cli, s.srv.dir, row)
	}
	return s.store.storyGet(s.srv.dir, r, fetch)
}

// setStorySeen marks a story seen. It reports whether that was news: only the first time is.
func (t *storeTx) setStorySeen(poster, id string) bool {
	if t.exec("UPDATE stories SET seen = 1 WHERE poster = ? AND id = ? AND seen = 0", poster, id) > 0 {
		t.stories = true
		return true
	}
	return false
}

func (st *Store) markStorySeen(poster, id string) bool {
	fresh := false
	st.runOp(func(t *storeTx) { fresh = t.setStorySeen(poster, id) })
	return fresh
}

// story.seen: the first time, the poster gets the read receipt, as WhatsApp's own apps send one: hypermeow sends it
// as "read-self", to our own devices only, when our read receipts are off.
func (s *Session) handleStorySeen(req json.RawMessage) (any, error) {
	r, err := parseStoryReq(req, "story.seen")
	if err != nil {
		return nil, err
	}
	if r.Poster == ownStory { // ours are born seen; this only keeps a viewer's call harmless
		s.store.markStorySeen(r.Poster, r.ID)
		return nil, nil
	}
	cli, poster, err := s.linked(r.Poster)
	if err != nil {
		return nil, err
	}
	if s.store.markStorySeen(r.Poster, r.ID) {
		go func() { // a network call, and the viewer needn't wait for it
			ctx, cancel := context.WithTimeout(context.Background(), netTimeout)
			defer cancel()
			if err := cli.MarkRead(ctx, []types.MessageID{r.ID}, time.Now(), types.StatusBroadcastJID, poster); err != nil {
				s.store.log.Warnf("story %s: read receipt: %v", r.ID, err)
			}
		}()
	}
	return nil, nil
}

// storyView handles a read receipt of status@broadcast: a contact who opens a story of ours sends one, and that is
// the story's list of viewers. Kept once per story and viewer, for a story of ours that is here.
func (st *Store) storyView(ctx context.Context, t *storeTx, cli *whatsmeow.Client, e *events.Receipt) {
	if e.IsFromMe || e.Type != types.ReceiptTypeRead || e.Sender.IsEmpty() {
		return
	}
	viewer := chatKey(ctx, t, cli.Store.LIDs, e.Sender, e.SenderAlt)
	name := resolveName(ctx, cli, e.Sender, e.SenderAlt, "")
	ts := e.Timestamp.Unix()
	if e.Timestamp.IsZero() {
		ts = time.Now().Unix()
	}
	for _, id := range e.MessageIDs {
		if t.addStoryView(id, viewer, name, ts) {
			st.log.Infof("story %s viewed by %s", id, viewer)
		}
	}
}

func (t *storeTx) addStoryView(id, viewer, name string, ts int64) bool {
	if t.exec(`INSERT OR IGNORE INTO story_views(id, viewer, name, ts)
SELECT ?, ?, NULLIF(?, ''), ? WHERE EXISTS(SELECT 1 FROM stories WHERE poster = ? AND id = ?)`,
		id, viewer, name, ts, ownStory, id) == 0 {
		return false
	}
	t.views = true
	return true
}
