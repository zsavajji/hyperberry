package main

import (
	"context"
	"encoding/json"
	"mime"
	"os"
	"path/filepath"
	"strings"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/proto/waE2E"
	"github.com/polymorfa/hypermeow/types"
	"google.golang.org/protobuf/proto"
)

// ponytail: maxSendSize is a fixed cap picked for a phone's upload time, not memory. Raise it if
// it gets in the way.
const maxSendSize = 100 << 20

const maxThumb = 16 << 10

// mediaTimeout: a video of tens of MB takes minutes on mobile data, past sendTimeout's minute.
const mediaTimeout = 10 * time.Minute

var sendMimes = func() map[string]string {
	m := map[string]string{".jpg": "image/jpeg", ".jpeg": "image/jpeg"}
	for typ, ext := range mediaExts {
		m[ext] = typ
	}
	return m
}()

// ponytail: PNG and GIF go as documents rather than being re-encoded; re-encode to JPEG (losing
// GIF's frames) if people expect them as pictures.
func sendKind(path string) (kind int, mimeType string) {
	ext := strings.ToLower(filepath.Ext(path))
	switch ext {
	case ".jpg", ".jpeg":
		kind = msgPhoto
	case ".mp4", ".3gp", ".mov":
		kind = msgVideo
	case ".mp3", ".m4a", ".aac", ".amr", ".ogg", ".wav":
		kind = msgAudio
	default:
		kind = msgDoc
	}
	if mimeType = sendMimes[ext]; mimeType == "" {
		mimeType = mime.TypeByExtension(ext)
	}
	if typ, _, err := mime.ParseMediaType(mimeType); err == nil { // "text/html; charset=utf-8" goes as text/html
		return kind, typ
	}
	return kind, "application/octet-stream"
}

// mediaSendReq: Thumb (a JPEG, base64), Width and Height are a photo's, made by the UI: the engine
// never decodes a picture, its memory is too small. Caption goes with a photo or a video only; the
// UI sends the other kinds' as a text message.
type mediaSendReq struct {
	Chat, Path, Quote, Caption string
	ID                         string
	Original                   string // the file Path is a copy of, if it is one: extra.original records it, not Path
	Thumb                      []byte
	File                       bool // as a document whatever the extension: the staged bar's As file on a JPEG
	Width, Height              int
	size                       int64
}

func parseMediaSend(req json.RawMessage) (mediaSendReq, error) {
	var r mediaSendReq
	if err := json.Unmarshal(req, &r); err != nil || !filepath.IsAbs(r.Path) || (r.Original != "" && !filepath.IsAbs(r.Original)) {
		return r, &Error{"bad_request", "media.send needs chat and an absolute path (thumb is base64, original is absolute too)"}
	}
	if len(r.Thumb) > maxThumb || r.Width < 0 || r.Height < 0 {
		return r, &Error{"bad_request", "media.send: thumb is at most 16 KB, width and height aren't negative"}
	}
	fi, err := os.Stat(r.Path)
	switch {
	case err != nil || !fi.Mode().IsRegular():
		return r, &Error{"bad_request", "not a file: " + r.Path}
	case fi.Size() > maxSendSize:
		return r, &Error{"bad_request", "over 100 MB: " + r.Path}
	}
	r.size = fi.Size()
	return r, nil
}

type mediaOut struct {
	row     msgRow
	mime    string
	quote   msgRow
	created bool
	// poster is a video's thumbnail as the message carries it (the UI draws one with a play mark).
	// Our own row keeps none; the send keeps it in outbox-engine/<id>.poster until it is over, for a
	// rebuild after a restart.
	poster []byte
}

func (r mediaSendReq) kind() (kind int, mimeType string) {
	kind, mimeType = sendKind(r.Path)
	if r.File {
		kind = msgDoc
	}
	return kind, mimeType
}

// queueMedia is the one place both accounts build the row. A photo's or a video's caption is its
// text; the other kinds ignore it.
func (st *Store) queueMedia(jid types.JID, r mediaSendReq, id string) *mediaOut {
	kind, mimeType := r.kind()
	o := &mediaOut{mime: mimeType, row: msgRow{Chat: r.Chat, ID: id, TS: time.Now().Unix(), Out: true,
		State: stateSending, Kind: kind, Size: r.size, Path: r.Path, MediaState: 2}}
	switch kind {
	case msgPhoto:
		o.row.Thumb, o.row.Width, o.row.Height, o.row.Text = r.Thumb, r.Width, r.Height, r.Caption
	case msgVideo:
		o.row.Text, o.poster = r.Caption, r.Thumb
	case msgDoc:
		o.row.Text = filepath.Base(r.Path)
	}
	if r.Original != "" { // the file the row's path stands for, which it goes back to once the send is over
		o.row.Extra = withOriginal(o.row.Extra, r.Original)
	}
	o.quote, o.created = st.queueRow(jid, r.Chat, r.Quote, o.row)
	return o
}

var uploadTypes = map[int]whatsmeow.MediaType{msgPhoto: whatsmeow.MediaImage, msgVideo: whatsmeow.MediaVideo,
	msgAudio: whatsmeow.MediaAudio, msgDoc: whatsmeow.MediaDocument}

// ponytail: a video has no length, and its thumbnail is the UI's poster, not a frame: nothing here
// can decode one.
func mediaMessage(o *mediaOut, up whatsmeow.UploadResponse, ci *waE2E.ContextInfo) *waE2E.Message {
	r := o.row
	switch r.Kind {
	case msgPhoto:
		img := &waE2E.ImageMessage{URL: &up.URL, DirectPath: &up.DirectPath, MediaKey: up.MediaKey,
			FileEncSHA256: up.FileEncSHA256, FileSHA256: up.FileSHA256, FileLength: &up.FileLength, Mimetype: &o.mime,
			JPEGThumbnail: r.Thumb, ContextInfo: ci}
		if r.Text != "" {
			img.Caption = &r.Text
		}
		if r.Width > 0 && r.Height > 0 {
			img.Width, img.Height = proto.Uint32(uint32(r.Width)), proto.Uint32(uint32(r.Height))
		}
		return &waE2E.Message{ImageMessage: img}
	case msgVideo:
		vid := &waE2E.VideoMessage{URL: &up.URL, DirectPath: &up.DirectPath, MediaKey: up.MediaKey,
			FileEncSHA256: up.FileEncSHA256, FileSHA256: up.FileSHA256, FileLength: &up.FileLength, Mimetype: &o.mime,
			JPEGThumbnail: o.poster, ContextInfo: ci}
		if r.Text != "" {
			vid.Caption = &r.Text
		}
		return &waE2E.Message{VideoMessage: vid}
	case msgAudio:
		return &waE2E.Message{AudioMessage: &waE2E.AudioMessage{URL: &up.URL, DirectPath: &up.DirectPath, MediaKey: up.MediaKey,
			FileEncSHA256: up.FileEncSHA256, FileSHA256: up.FileSHA256, FileLength: &up.FileLength, Mimetype: &o.mime,
			PTT: proto.Bool(false), ContextInfo: ci}}
	}
	return &waE2E.Message{DocumentMessage: &waE2E.DocumentMessage{URL: &up.URL, DirectPath: &up.DirectPath, MediaKey: up.MediaKey,
		FileEncSHA256: up.FileEncSHA256, FileSHA256: up.FileSHA256, FileLength: &up.FileLength, Mimetype: &o.mime,
		FileName: &r.Text, Title: &r.Text, ContextInfo: ci}}
}

func (s *Session) handleMediaSend(req json.RawMessage) (any, error) {
	r, err := parseMediaSend(req)
	if err != nil {
		return nil, err
	}
	cli, jid, id, dup, err := s.beginSend(r.Chat, r.ID)
	if err != nil {
		return nil, err
	}
	if dup {
		return sendReply(cli, id), nil
	}
	// The row's path is the kept file; the file it was made from (the caller's original, else Path) is its extra.original.
	var poster []byte
	if kind, _ := r.kind(); kind == msgVideo {
		poster = r.Thumb
	}
	kept, err := s.files().keep(id, r.Path, poster)
	if err != nil {
		return nil, &Error{"copy_failed", err.Error()}
	}
	if r.Original == "" {
		r.Original = r.Path
	}
	r.Path = kept
	o := s.store.queueMedia(jid, r, id)
	go func() {
		s.nameNew(cli, jid, r.Chat, o.created)
		s.kick(r.Chat)
	}()
	return sendReply(cli, id), nil
}

// uploadTemp makes the file the upload encrypts into, under cache/upload/. A crash leaves it
// there; pruneCache sweeps stale ones after a day.
func uploadTemp(dir string) (*os.File, func(), error) {
	d := filepath.Join(dir, "cache", "upload")
	if err := os.MkdirAll(d, 0o755); err != nil {
		return nil, nil, err
	}
	f, err := os.CreateTemp(d, "up-*")
	if err != nil {
		return nil, nil, err
	}
	return f, func() { f.Close(); os.Remove(f.Name()) }, nil
}

func (s *Session) uploadFile(ctx context.Context, cli *whatsmeow.Client, path string, typ whatsmeow.MediaType) (whatsmeow.UploadResponse, error) {
	f, err := os.Open(path)
	if err != nil {
		return whatsmeow.UploadResponse{}, err
	}
	defer f.Close()
	tmp, done, err := uploadTemp(s.srv.dir)
	if err != nil {
		return whatsmeow.UploadResponse{}, err
	}
	defer done()
	return cli.UploadReader(ctx, f, tmp, typ)
}

func (s *Session) uploadMedia(cli *whatsmeow.Client, jid types.JID, o *mediaOut) (sendDone, error) {
	chat, id := o.row.Chat, o.row.ID
	ctx, cancel := context.WithTimeout(context.Background(), mediaTimeout)
	defer cancel()
	up, err := s.uploadFile(ctx, cli, o.row.Path, uploadTypes[o.row.Kind])
	if err == nil {
		var ci *waE2E.ContextInfo
		if o.quote.ID != "" {
			ci = quoteInfo(cli, chat, o.quote)
		}
		var resp whatsmeow.SendResponse
		if resp, err = cli.SendMessage(ctx, jid, mediaMessage(o, up, ci), whatsmeow.SendRequestExtra{ID: id}); err == nil {
			info, _ := json.Marshal(mediaInfo{up.DirectPath, up.MediaKey, up.FileEncSHA256, up.FileSHA256, up.FileLength, o.mime})
			return sendDone{ts: resp.Timestamp.Unix(), media: string(info)}, nil
		}
	}
	return sendDone{}, err
}
