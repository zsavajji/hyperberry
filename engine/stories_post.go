package main

import (
	"context"
	"database/sql"
	"encoding/json"
	"errors"
	"io"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/proto/waE2E"
	"github.com/polymorfa/hypermeow/types"
	"google.golang.org/protobuf/proto"
)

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
