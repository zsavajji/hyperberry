package main

import (
	"context"
	"database/sql"
	"encoding/base64"
	"encoding/json"
	"errors"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"sync"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/proto/waE2E"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
	"google.golang.org/protobuf/proto"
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

func (st *Store) storyQuote(poster, id string) (kind int, text string, thumb []byte, ok bool) {
	st.runOp(func(t *storeTx) {
		var txt sql.NullString
		ok = t.tx.QueryRow("SELECT kind, text, thumb FROM stories WHERE poster = ? AND id = ?", poster, id).Scan(&kind, &txt, &thumb) == nil
		text = txt.String
	})
	return
}

// quotedStory is the post as WhatsApp's own apps quote it, so the poster sees "replied to your status" with the picture.
func quotedStory(kind int, text string, thumb []byte) *waE2E.Message {
	switch kind {
	case msgPhoto:
		return &waE2E.Message{ImageMessage: &waE2E.ImageMessage{Caption: proto.String(text), JPEGThumbnail: thumb}}
	case msgVideo:
		return &waE2E.Message{VideoMessage: &waE2E.VideoMessage{Caption: proto.String(text), JPEGThumbnail: thumb}}
	}
	return &waE2E.Message{Conversation: proto.String(text)}
}

func storyReplyMessage(poster, id, text string, quoted *waE2E.Message) *waE2E.Message {
	return &waE2E.Message{ExtendedTextMessage: &waE2E.ExtendedTextMessage{Text: &text, ContextInfo: &waE2E.ContextInfo{
		StanzaID: &id, Participant: &poster, RemoteJID: proto.String(types.StatusBroadcastJID.String()), QuotedMessage: quoted}}}
}

// story.reply: our text to the poster's 1:1 chat; the quote names status@broadcast and the poster, as a reply to a status does.
func (s *Session) handleStoryReply(req json.RawMessage) (any, error) {
	var r struct {
		Poster, ID, Text string
		NewID            string `json:"newId"` // the id the caller chose for the reply
	}
	if err := json.Unmarshal(req, &r); err != nil || r.Poster == "" || r.ID == "" || strings.TrimSpace(r.Text) == "" {
		return nil, &Error{"bad_request", "story.reply needs poster, id and non-empty text"}
	}
	cli, jid, id, dup, err := s.beginSend(r.Poster, r.NewID)
	if err != nil {
		return nil, err
	}
	if dup {
		return sendReply(cli, id), nil
	}
	kind, text, thumb, ok := s.store.storyQuote(r.Poster, r.ID)
	if !ok {
		return nil, &Error{"not_found", "no such story"}
	}
	_, created := s.store.queueRow(jid, r.Poster, "", msgRow{Chat: r.Poster, ID: id, TS: time.Now().Unix(), Out: true, State: stateSending,
		Kind: msgText, Text: r.Text, QuoteID: r.ID, QuotePreview: clip(preview(kind, text, 0), 80),
		Extra: withStoryQuote("", r.Poster, thumb)})
	s.nameNew(cli, jid, r.Poster, created)
	s.kick(r.Poster)
	return sendReply(cli, id), nil
}

// story.react: sent to the poster alone through the status channel, as WhatsApp's own apps send it.
// Nothing is stored: the reaction belongs to no chat of ours.
func (s *Session) handleStoryReact(req json.RawMessage) (any, error) {
	var r struct{ Poster, ID, Emoji string }
	if err := json.Unmarshal(req, &r); err != nil || r.Poster == "" || r.ID == "" || r.Emoji == "" {
		return nil, &Error{"bad_request", "story.react needs poster, id and emoji"}
	}
	cli, jid, err := s.linked(r.Poster)
	if err != nil {
		return nil, err
	}
	if _, _, _, ok := s.store.storyQuote(r.Poster, r.ID); !ok {
		return nil, &Error{"not_found", "no such story"}
	}
	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	// Through the status channel, to the poster alone: a reaction sent as a direct message is delivered but the poster's
	// Android doesn't show it as a reaction to the status.
	recips, err := statusRecipients(ctx, cli, []string{r.Poster})
	if err != nil {
		return nil, err
	}
	msg := cli.BuildReaction(types.StatusBroadcastJID, jid, r.ID, r.Emoji)
	if _, err := cli.SendMessage(ctx, types.StatusBroadcastJID, msg, whatsmeow.SendRequestExtra{StatusRecipients: recips}); err != nil {
		return nil, err
	}
	return nil, nil
}

// statusRecipients turns chat keys into the recipients of a status. A LID key becomes the person's phone number when
// we know it, since the contacts the library sends a story to are phone numbers; anything that isn't a person is refused.
func statusRecipients(ctx context.Context, cli *whatsmeow.Client, keys []string) ([]types.JID, error) {
	var out []types.JID
	seen := map[string]bool{}
	for _, k := range keys {
		j, err := types.ParseJID(k)
		if err != nil || j.IsEmpty() || j.Server != types.DefaultUserServer && j.Server != types.HiddenUserServer {
			return nil, &Error{"bad_request", "not a person: " + k}
		}
		j = j.ToNonAD()
		if j.Server == types.HiddenUserServer {
			if pn, err := cli.Store.LIDs.GetPNForLID(ctx, j); err == nil && !pn.IsEmpty() {
				j = pn
			}
		}
		if !seen[j.String()] {
			seen[j.String()] = true
			out = append(out, j)
		}
	}
	return out, nil
}

// storyPostReq is story.post. The photo's thumbnail and size come from the UI: the engine can't make them.
type storyPostReq struct {
	Path, Caption, Text string
	Thumb               []byte
	Width, Height       int
	Bg, Fg              string // "#RRGGBB": the UI's JSON turns big numbers into 4.27867e+09, so no ARGB numbers here
	Font                int
	// Audience is chat keys; none means everyone the account's status privacy settings name.
	Audience []string
}

// storyColour reads a "#RRGGBB" into the opaque ARGB number WhatsApp's text statuses carry; "" is def.
func storyColour(s string, def uint32) (uint32, bool) {
	if s == "" {
		return def, true
	}
	v, err := strconv.ParseUint(strings.TrimPrefix(s, "#"), 16, 32)
	return 0xFF000000 | uint32(v), err == nil && len(strings.TrimPrefix(s, "#")) == 6
}

// copyFile copies src to dst through a temporary name, so a crash leaves no half file that looks done.
func copyFile(src, dst string) error {
	in, err := os.Open(src)
	if err != nil {
		return err
	}
	defer in.Close()
	if err := os.MkdirAll(filepath.Dir(dst), 0o755); err != nil {
		return err
	}
	tmp := dst + ".tmp"
	out, err := os.Create(tmp)
	if err != nil {
		return err
	}
	_, err = io.Copy(out, in)
	if err == nil {
		err = out.Sync()
	}
	if cerr := out.Close(); err == nil {
		err = cerr
	}
	if err == nil {
		err = os.Rename(tmp, dst)
	}
	if err != nil {
		os.Remove(tmp)
	}
	return err
}

// story.post answers at once, with the id: our story is in the table (born seen, with its own copy of the file) before
// the upload starts, and the upload and the send run after the reply, in the stories' worker, since requests are handled one
// at a time and a video takes minutes. The outcome comes as a storyop event; a failure takes the story out again.
func (s *Session) handleStoryPost(req json.RawMessage) (any, error) {
	var r storyPostReq
	if err := json.Unmarshal(req, &r); err != nil || len(r.Thumb) > maxThumb || r.Width < 0 || r.Height < 0 ||
		(r.Path == "") == (strings.TrimSpace(r.Text) == "") {
		return nil, &Error{"bad_request", "story.post needs an absolute path (thumb is base64) or text, not both"}
	}
	bg, okBg := storyColour(r.Bg, 0xFF075E54)
	fg, okFg := storyColour(r.Fg, 0xFFFFFFFF)
	if !okBg || !okFg {
		return nil, &Error{"bad_request", "story.post: bg and fg are #RRGGBB"}
	}
	cli, err := s.linkedClient()
	if err != nil {
		return nil, err
	}
	if len(r.Audience) > 0 { // checked here, resolved again when it is posted
		if _, err = statusRecipients(context.Background(), cli, r.Audience); err != nil {
			return nil, err
		}
	}
	id := cli.GenerateMessageID()
	row := msgRow{Chat: ownStory, ID: id, TS: time.Now().Unix(), MediaState: 2}
	if r.Path != "" {
		fi, err := os.Stat(r.Path)
		switch {
		case !filepath.IsAbs(r.Path) || err != nil || !fi.Mode().IsRegular():
			return nil, &Error{"bad_request", "not a file: " + r.Path}
		case fi.Size() > maxSendSize:
			return nil, &Error{"bad_request", "over 100 MB: " + r.Path}
		}
		kind, mimeType := sendKind(r.Path)
		if kind != msgPhoto && kind != msgVideo {
			return nil, &Error{"bad_request", "a story is a photo, a video or text"}
		}
		row.Kind, row.Text, row.Size = kind, strings.TrimSpace(r.Caption), fi.Size()
		row.Path = storyTarget(s.srv.dir, row, mimeType)
		if err := copyFile(r.Path, row.Path); err != nil {
			return nil, err
		}
		if kind == msgPhoto {
			row.Thumb, row.Width, row.Height = r.Thumb, r.Width, r.Height
		} else if len(r.Thumb) > 0 { // goes in the message only: our own tile marks a video itself
			writeFile(posterPath(s.srv.dir, id), r.Thumb)
		}
	} else {
		row.Kind, row.Text, row.MediaState = msgText, strings.TrimSpace(r.Text), 0
		x := map[string]any{}
		keep(x, "bg", bg)
		keep(x, "fg", fg)
		keep(x, "font", r.Font)
		if b, err := json.Marshal(x); err == nil && len(x) > 0 {
			row.Extra = string(b)
		}
	}
	// Pending until posted: the worker posts it from its row, as it does after a restart.
	row.Extra = withKey(row.Extra, "pending", "true")
	if b, err := json.Marshal(r.Audience); err == nil && len(r.Audience) > 0 {
		row.Extra = withKey(row.Extra, "audience", string(b))
	}
	s.store.runOp(func(t *storeTx) { t.insertStory(row, true) })
	s.kick(ownStory)
	return map[string]string{"id": id}, nil
}

// postStory posts our pending story, rebuilt from its row: it uploads and sends it to status@broadcast. One that can't be
// rebuilt, or whose audience can't be resolved, is taken out as a failed post is. down says the connection was gone: the
// story stays pending, for the next gate opening.
func (s *Session) postStory(cli *whatsmeow.Client, row msgRow) (down bool) {
	var x struct {
		Bg, Fg   uint32
		Font     int
		Audience []string
	}
	json.Unmarshal([]byte(row.Extra), &x)
	var recips []types.JID
	var err error
	if row.Kind != msgText {
		if fi, serr := os.Stat(row.Path); serr != nil || !fi.Mode().IsRegular() {
			err = errors.New("its file is gone")
		}
	}
	if err == nil && len(x.Audience) > 0 {
		recips, err = statusRecipients(context.Background(), cli, x.Audience)
	}
	if err == nil {
		ctx, cancel := context.WithTimeout(context.Background(), mediaTimeout)
		defer cancel()
		var msg *waE2E.Message
		if row.Kind == msgText {
			msg = &waE2E.Message{ExtendedTextMessage: &waE2E.ExtendedTextMessage{Text: &row.Text, BackgroundArgb: proto.Uint32(x.Bg),
				TextArgb: proto.Uint32(x.Fg), Font: waE2E.ExtendedTextMessage_FontType(x.Font).Enum()}}
		} else {
			var up whatsmeow.UploadResponse
			if up, err = s.uploadFile(ctx, cli, row.Path, uploadTypes[row.Kind]); err == nil {
				msg = mediaMessage(s.mediaOf(row), up, nil)
			}
		}
		if err == nil {
			_, err = cli.SendMessage(ctx, types.StatusBroadcastJID, msg, whatsmeow.SendRequestExtra{ID: row.ID, StatusRecipients: recips})
		}
		if err != nil && !cli.IsConnected() {
			return true
		}
	}
	os.Remove(posterPath(s.srv.dir, row.ID))
	if err != nil {
		s.log.Warnf("story %s: post: %v", row.ID, err)
		s.store.ops <- func(t *storeTx) { t.deleteStory(ownStory, row.ID) }
	} else {
		s.store.ops <- func(t *storeTx) { t.storyPosted(row.ID) }
	}
	s.srv.Emit("storyop", map[string]any{"cmd": "post", "id": row.ID, "ok": err == nil})
	return false
}

// storyPosted ends a story of ours being pending: its extra keeps the colours and font alone.
func (t *storeTx) storyPosted(id string) {
	t.exec("UPDATE stories SET extra = NULLIF(json_remove(extra, '$.pending', '$.audience'), '{}') WHERE poster = ? AND id = ?", ownStory, id)
}

// pendingStories skips a story over its 24 hours: the sweep's.
func (st *Store) pendingStories(now int64) []msgRow {
	var out []msgRow
	st.runOp(func(t *storeTx) {
		rows, err := t.tx.Query(`SELECT id, ts, kind, COALESCE(text, ''), thumb, COALESCE(width, 0), COALESCE(height, 0), COALESCE(path, ''), extra
FROM stories WHERE poster = ? AND json_extract(extra, '$.pending') = 1 AND ts > ? ORDER BY ts, rowid`, ownStory, now-storyLife)
		if err != nil {
			t.log.Warnf("pending stories: %v", err)
			return
		}
		defer rows.Close()
		for rows.Next() {
			r := msgRow{Chat: ownStory}
			var extra sql.NullString
			if rows.Scan(&r.ID, &r.TS, &r.Kind, &r.Text, &r.Thumb, &r.Width, &r.Height, &r.Path, &extra) == nil {
				r.Extra = extra.String
				out = append(out, r)
			}
		}
	})
	return out
}

// story.delete answers at once; the row goes when the revoke has been sent, and a storyop event says how it went.
func (s *Session) handleStoryDelete(req json.RawMessage) (any, error) {
	var r struct{ ID string }
	if err := json.Unmarshal(req, &r); err != nil || r.ID == "" {
		return nil, &Error{"bad_request", "story.delete needs id"}
	}
	cli, err := s.linkedClient()
	if err != nil {
		return nil, err
	}
	if _, _, _, ok := s.store.storyQuote(ownStory, r.ID); !ok {
		return nil, &Error{"not_found", "no such story of ours"}
	}
	go func() {
		ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
		defer cancel()
		_, err := cli.SendMessage(ctx, types.StatusBroadcastJID, cli.BuildRevoke(types.StatusBroadcastJID, types.EmptyJID, r.ID))
		if err == nil {
			s.store.ops <- func(t *storeTx) { t.deleteStory(ownStory, r.ID) }
		} else {
			s.log.Warnf("story %s: delete: %v", r.ID, err)
		}
		s.srv.Emit("storyop", map[string]any{"cmd": "delete", "id": r.ID, "ok": err == nil})
	}()
	return nil, nil
}

// withStoryQuote marks a message's extra as a reply to a story: story true, sposter whose story it is (ownStory for ours,
// else the chat's key), and qthumb the story's thumbnail as base64 when it has one.
func withStoryQuote(extra, poster string, thumb []byte) string {
	x := map[string]json.RawMessage{}
	if extra != "" && json.Unmarshal([]byte(extra), &x) != nil {
		return extra
	}
	x["story"] = json.RawMessage("true")
	if b, err := json.Marshal(poster); err == nil {
		x["sposter"] = b
	}
	if len(thumb) > 0 && len(thumb) <= 24<<10 {
		if b, err := json.Marshal(base64.StdEncoding.EncodeToString(thumb)); err == nil {
			x["qthumb"] = b
		}
	}
	b, err := json.Marshal(x)
	if err != nil {
		return extra
	}
	return string(b)
}

func quotedThumb(m *waE2E.Message) []byte {
	if t := m.GetImageMessage().GetJPEGThumbnail(); len(t) > 0 {
		return t
	}
	return m.GetVideoMessage().GetJPEGThumbnail()
}

// storyReaction handles someone's reaction to a story of ours, which reaches us as a status message: it becomes a message
// from them in their chat, the emoji quoting the story, so it is unread and alerts as any message does. Reactions to anything else, and ours, are dropped.
func (st *Store) storyReaction(ctx context.Context, t *storeTx, cli *whatsmeow.Client, e *events.Message, r *waE2E.ReactionMessage) {
	emoji := strings.TrimSpace(r.GetText())
	if emoji == "" || e.Info.IsFromMe { // an empty one takes a reaction back
		return
	}
	var kind int
	var text sql.NullString
	var thumb []byte
	if t.tx.QueryRow("SELECT kind, text, thumb FROM stories WHERE poster = ? AND id = ?", ownStory, r.GetKey().GetID()).Scan(&kind, &text, &thumb) != nil {
		st.log.Infof("status reaction %s: not to a story of ours", e.Info.ID)
		return
	}
	key := chatKey(ctx, t, cli.Store.LIDs, e.Info.Sender, e.Info.SenderAlt)
	t.ensureChat(key, chatUser)
	t.setName(key, resolveName(ctx, cli, e.Info.Sender, e.Info.SenderAlt, e.Info.PushName))
	row := msgRow{Chat: key, ID: e.Info.ID, TS: e.Info.Timestamp.Unix(), State: stateRead, Kind: msgText, Text: emoji,
		QuoteID: r.GetKey().GetID(), QuotePreview: clip(preview(kind, text.String, 0), 80), Extra: withStoryQuote("", ownStory, thumb)}
	if t.insertMessage(row) {
		t.setLast(key, row.TS, chatPreview(row), false, stateRead)
		t.addUnread(key, 1)
		t.notifyIncoming(key)
	}
}
