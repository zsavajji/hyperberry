package main

import (
	"context"
	"database/sql"
	"encoding/base64"
	"encoding/json"
	"strings"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/proto/waE2E"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
	"google.golang.org/protobuf/proto"
)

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
