package main

import (
	"context"
	"encoding/json"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/proto/waCommon"
	"github.com/polymorfa/hypermeow/proto/waE2E"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
)

// reactions: sender is the reactor's chat key as messages.sender has it, "" for us.

// Reactions arrive out of order (history, a live one, the echo from our other devices), so the
// newest by ts wins and a removal (emoji "") only takes a reaction no newer than itself. The
// message is named as changed only when a row did change.
// ponytail: no tombstones, so a removal that comes before the reaction it removes lets that one
// stay; keep removed rows (an empty emoji) if it shows.
func (t *storeTx) setReaction(chat, msg, sender, name, emoji string, ts int64) {
	var n int64
	if emoji == "" {
		n = t.exec("DELETE FROM reactions WHERE chat = ? AND msg = ? AND sender = ? AND ts <= ?", chat, msg, sender, ts)
	} else {
		n = t.exec(`INSERT INTO reactions(chat, msg, sender, sender_name, emoji, ts)
VALUES(?1, ?2, ?3, NULLIF(?4, ''), ?5, ?6)
ON CONFLICT(chat, msg, sender) DO UPDATE SET emoji = excluded.emoji,
  sender_name = COALESCE(excluded.sender_name, reactions.sender_name), ts = excluded.ts
WHERE excluded.ts >= reactions.ts AND (excluded.emoji != reactions.emoji OR excluded.ts > reactions.ts)`,
			chat, msg, sender, name, emoji, ts)
	}
	if n > 0 {
		t.changed(chat, msg)
	}
}

func (t *storeTx) reactPreview(chat string, ts int64, who, emoji string, out bool) {
	state := stateRead
	if out {
		state = stateSent
	}
	t.setLast(chat, ts, who+" reacted "+emoji, out, state)
}

// WhatsApp doesn't echo it back, so the row and the preview are written here.
func (t *storeTx) reactedByUs(chat, msg, emoji string, ts int64) {
	t.setReaction(chat, msg, "", "", emoji, ts)
	if emoji != "" {
		t.reactPreview(chat, ts, "You", emoji, true)
	}
}

// "" for us. In a 1:1 chat the actor is the chat's own key: history addresses them by the chat's
// JID alone (ParseWebMessage), and chatKey(Sender, SenderAlt) would not always find the LID the
// chat is keyed by.
func actorKey(ctx context.Context, t *storeTx, cli *whatsmeow.Client, key string, e *events.Message) string {
	switch {
	case e.Info.IsFromMe:
		return ""
	case e.Info.IsGroup:
		return chatKey(ctx, t, cli.Store.LIDs, e.Info.Sender, e.Info.SenderAlt)
	}
	return key
}

func liveReaction(ctx context.Context, t *storeTx, cli *whatsmeow.Client, key string, e *events.Message, r *waE2E.ReactionMessage, name string) {
	ts := r.GetSenderTimestampMS() / 1000
	if ts == 0 {
		ts = e.Info.Timestamp.Unix()
	}
	sender, who := actorKey(ctx, t, cli, key, e), "You"
	if !e.Info.IsFromMe {
		who = firstWord(name)
	}
	t.setReaction(key, r.GetKey().GetID(), sender, name, r.GetText(), ts)
	if r.GetText() != "" {
		t.reactPreview(key, e.Info.Timestamp.Unix(), who, r.GetText(), e.Info.IsFromMe)
	}
}

// ponytail: a reaction to a message chats.db doesn't hold stays as a row of its own; prune if
// chats.db grows.
func historyReactions(ctx context.Context, t *storeTx, cli *whatsmeow.Client, key string, chat, alt types.JID, ev *events.Message) {
	for _, r := range ev.SourceWebMsg.GetReactions() {
		ts := r.GetSenderTimestampMS() / 1000
		if ts == 0 {
			ts = ev.Info.Timestamp.Unix()
		}
		if sender, name, ok := historyActor(ctx, t, cli, key, chat, alt, r.GetKey()); ok {
			t.setReaction(key, ev.Info.ID, sender, name, r.GetText(), ts)
		}
	}
}

// ok is false for a group message with no sender.
func historyActor(ctx context.Context, t *storeTx, cli *whatsmeow.Client, key string, chat, alt types.JID, k *waCommon.MessageKey) (sender, name string, ok bool) {
	if k.GetFromMe() {
		return "", "", true
	}
	who, whoAlt := chat, alt
	sender = key
	if chat.Server == types.GroupServer {
		p, err := types.ParseJID(k.GetParticipant())
		if err != nil || p.IsEmpty() {
			return "", "", false
		}
		who, whoAlt = p, types.EmptyJID
		sender = chatKey(ctx, t, cli.Store.LIDs, p, types.EmptyJID)
	}
	return sender, resolveName(ctx, cli, who, whoAlt, ""), true
}

// In a 1:1 chat their reactions are keyed by the chat itself, so that key moves too. What can't
// move, because the LID chat has the row already, is dropped.
func moveReactions(tx *storeTx, from, to string) {
	tx.exec("UPDATE OR IGNORE reactions SET chat = ? WHERE chat = ?", to, from)
	tx.exec("DELETE FROM reactions WHERE chat = ?", from)
	tx.exec("UPDATE OR IGNORE reactions SET sender = ?1 WHERE chat = ?2 AND sender = ?3", to, to, from)
	tx.exec("DELETE FROM reactions WHERE chat = ? AND sender = ?", to, from)
}

type reactReq struct{ Chat, ID, Emoji string }

func parseReact(req json.RawMessage) (reactReq, error) {
	var r reactReq
	if err := json.Unmarshal(req, &r); err != nil || r.Chat == "" || r.ID == "" {
		return r, &Error{"bad_request", "msg.react needs chat and id"}
	}
	return r, nil
}

func (st *Store) reactable(chat, id string) (msgRow, error) {
	var row msgRow
	var ok bool
	if err := st.runOp(func(t *storeTx) { row, ok = t.messageByID(chat, id) }); err != nil {
		return row, err
	}
	if !ok || isCallID(id) { // a call row is ours alone: WhatsApp has no such message
		return row, &Error{"not_found", "no such message"}
	}
	return row, nil
}

// reactSender is the sender BuildReaction wants for a reaction to row: empty for our own message
// (the key then says it is ours), the chat for theirs in a 1:1 chat, the sender in a group.
func reactSender(row msgRow, chat types.JID) (types.JID, error) {
	switch {
	case row.Out:
		return types.EmptyJID, nil
	case row.Sender != "":
		if j, err := types.ParseJID(row.Sender); err == nil {
			return j, nil
		}
	case chatKind(chat) == chatUser:
		return chat, nil
	}
	// An empty sender would make the key ours.
	return types.EmptyJID, &Error{"not_found", "the message's sender is unknown"}
}

// Our own reaction is written here too, since WhatsApp doesn't echo our own sends to this device.
func (s *Session) handleReact(req json.RawMessage) (any, error) {
	r, err := parseReact(req)
	if err != nil {
		return nil, err
	}
	cli, jid, err := s.linked(r.Chat)
	if err != nil {
		return nil, err
	}
	row, err := s.store.reactable(r.Chat, r.ID)
	if err != nil {
		return nil, err
	}
	sender, err := reactSender(row, jid)
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	if _, err := cli.SendMessage(ctx, jid, cli.BuildReaction(jid, sender, r.ID, r.Emoji)); err != nil {
		return nil, err
	}
	now := time.Now().Unix()
	s.store.ops <- func(t *storeTx) { t.reactedByUs(r.Chat, r.ID, r.Emoji, now) }
	return nil, nil
}
