package main

import (
	"encoding/json"
	"strconv"
	"time"

	"github.com/polymorfa/hypermeow/proto/waE2E"
	"google.golang.org/protobuf/proto"
)

func forwardScore(extra string) int {
	var x struct{ Forwarded int }
	json.Unmarshal([]byte(extra), &x) // not JSON, or no such key: never forwarded
	return x.Forwarded
}

// forwardContent returns the forwarded message and its new score (the row's plus one). A media
// message points at the upload already on the server (its URL too: see mediaInfo.url), so nothing is
// downloaded or uploaded again.
func forwardContent(m msgRow) (*waE2E.Message, int, error) {
	if m.Deleted {
		return nil, 0, &Error{"not_found", "that message was deleted"}
	}
	score := forwardScore(m.Extra) + 1
	ci := &waE2E.ContextInfo{IsForwarded: proto.Bool(true), ForwardingScore: proto.Uint32(uint32(score))}
	switch m.Kind {
	case msgText:
		return &waE2E.Message{ExtendedTextMessage: &waE2E.ExtendedTextMessage{Text: &m.Text, ContextInfo: ci}}, score, nil
	case msgPhoto, msgVideo, msgDoc, msgAudio, msgVoice, msgSticker:
	default:
		return nil, 0, &Error{"bad_request", "this kind of message can't be forwarded"}
	}
	var info mediaInfo
	if json.Unmarshal([]byte(m.Media), &info) != nil || info.DirectPath == "" { // ours still sending, or failed
		return nil, 0, &Error{"bad_request", "this message's file isn't on WhatsApp's servers"}
	}
	msg := &waE2E.Message{}
	switch d := info.message(m.Kind).(type) {
	case *waE2E.ImageMessage:
		d.URL = info.url()
		d.JPEGThumbnail, d.ContextInfo = m.Thumb, ci
		if m.Text != "" {
			d.Caption = &m.Text
		}
		if m.Width > 0 && m.Height > 0 {
			d.Width, d.Height = proto.Uint32(uint32(m.Width)), proto.Uint32(uint32(m.Height))
		}
		msg.ImageMessage = d
	case *waE2E.VideoMessage:
		d.URL = info.url()
		d.JPEGThumbnail, d.ContextInfo = m.Thumb, ci
		if m.Text != "" {
			d.Caption = &m.Text
		}
		msg.VideoMessage = d
	case *waE2E.DocumentMessage:
		d.URL = info.url()
		d.FileName, d.Title, d.ContextInfo = &m.Text, &m.Text, ci
		msg.DocumentMessage = d
	case *waE2E.StickerMessage:
		d.URL = info.url()
		d.ContextInfo = ci
		msg.StickerMessage = d
		if info.lottie() { // wrapped, as WhatsApp sends one
			d.IsLottie, d.IsAnimated = proto.Bool(true), proto.Bool(true)
			msg = &waE2E.Message{LottieStickerMessage: &waE2E.FutureProofMessage{Message: msg}}
		}
	case *waE2E.AudioMessage:
		d.URL = info.url()
		d.PTT, d.ContextInfo = proto.Bool(m.Kind == msgVoice), ci
		if m.Kind == msgVoice {
			d.Seconds, d.Waveform = proto.Uint32(uint32(m.Duration)), m.Waveform
		}
		msg.AudioMessage = d
	}
	return msg, score, nil
}

type forwardReq struct {
	Chat, ID, To string
	NewID        string `json:"newId"`
}

func parseForward(req json.RawMessage) (forwardReq, error) {
	var r forwardReq
	if err := json.Unmarshal(req, &r); err != nil || r.Chat == "" || r.ID == "" || r.To == "" {
		return r, &Error{"bad_request", "msg.forward needs chat, id and to"}
	}
	return r, nil
}

func (st *Store) forwardCopy(r forwardReq, id string, now int64) (*waE2E.Message, msgRow, error) {
	rows, _ := st.deletable(r.Chat, []string{r.ID}, false)
	if len(rows) == 0 {
		return nil, msgRow{}, &Error{"not_found", "no such message"}
	}
	m := rows[0]
	msg, score, err := forwardContent(m)
	if err != nil {
		return nil, msgRow{}, err
	}
	return msg, msgRow{Chat: r.To, ID: id, TS: now, Out: true, State: stateSending, Kind: m.Kind, Text: m.Text,
		Thumb: m.Thumb, Width: m.Width, Height: m.Height, Size: m.Size, Path: m.Path, Media: m.Media,
		MediaState: m.MediaState, Duration: m.Duration, Waveform: m.Waveform, Sticker: m.Sticker,
		Extra: withKey("", "forwarded", strconv.Itoa(score))}, nil
}

func (s *Session) handleForward(req json.RawMessage) (any, error) {
	r, err := parseForward(req)
	if err != nil {
		return nil, err
	}
	cli, jid, id, dup, err := s.beginSend(r.To, r.NewID)
	if err != nil {
		return nil, err
	}
	if dup {
		return sendReply(cli, id), nil
	}
	_, row, err := s.store.forwardCopy(r, id, time.Now().Unix())
	if err != nil {
		return nil, err
	}
	_, created := s.store.queueRow(jid, r.To, "", row)
	s.nameNew(cli, jid, r.To, created)
	s.kick(r.To)
	return sendReply(cli, id), nil
}
