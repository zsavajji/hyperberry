package main

import (
	"context"
	"encoding/json"
	"os"
	"strings"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
)

const channelPage = 30

func isChannel(key string) bool { return strings.HasSuffix(key, "@"+types.NewsletterServer) }

// syncChannels runs off the writer (network calls) and returns the followed channels' keys, nil on an error.
// ponytail: every channel on every connect; only on opening them if someone follows dozens.
func (st *Store) syncChannels(cli *whatsmeow.Client) []string {
	ctx, cancel := context.WithTimeout(context.Background(), netTimeout)
	defer cancel()
	list, err := cli.GetSubscribedNewsletters(ctx)
	if err != nil {
		st.log.Warnf("channels: %v", err)
		return nil
	}
	st.ops <- func(t *storeTx) {
		followed := map[string]bool{}
		for _, c := range list {
			key := c.ID.String()
			followed[key] = true
			t.ensureChat(key, chatNewsletter)
			t.setName(key, c.ThreadMeta.Name.Text)
		}
		for _, key := range t.channelKeys() {
			if !followed[key] {
				t.clearChat(key, true)
			}
		}
	}
	keys := make([]string, 0, len(list))
	for _, c := range list {
		st.channelPosts(cli, c.ID)
		keys = append(keys, c.ID.String())
	}
	return keys
}

// channelFetch is clientFetch for a channel: its picture comes with its details, by URL or by
// direct path (unencrypted).
// ponytail: handles both, since which one WhatsApp fills is not known.
func channelFetch(ctx context.Context, cli *whatsmeow.Client, jid types.JID, preview bool, existing string, dst func(string) string) (string, error) {
	meta, err := cli.GetNewsletterInfo(ctx, jid)
	if err != nil || meta == nil {
		return "", err // nil, nil: as unchanged
	}
	pic := meta.ThreadMeta.Picture
	if preview {
		pic = &meta.ThreadMeta.Preview
	}
	switch {
	case pic == nil || pic.ID == "" || pic.URL == "" && pic.DirectPath == "":
		return "", whatsmeow.ErrProfilePictureNotSet
	case pic.ID == existing:
		return "", nil
	}
	path := dst(pic.ID)
	get := streamURL(ctx, pic.URL)
	if pic.URL == "" {
		get = func(f *os.File) (string, error) {
			return "", cli.DownloadMediaWithOnlyPathToFile(ctx, pic.DirectPath, f)
		}
	}
	return downloadTo(strings.TrimSuffix(path, ".jpg")+".tmp", get, func(string) string { return path })
}

func (st *Store) channelPosts(cli *whatsmeow.Client, jid types.JID) {
	ctx, cancel := context.WithTimeout(context.Background(), netTimeout)
	defer cancel()
	posts, err := cli.GetNewsletterMessages(ctx, jid, &whatsmeow.GetNewsletterMessagesParams{Count: channelPage})
	if err != nil {
		st.log.Warnf("channel %s: %v", jid, err)
		return
	}
	st.ops <- func(t *storeTx) { st.writePosts(context.Background(), t, cli, jid, posts) }
}

// writePosts applies a fetch as history (no alert, no download); posts new to a channel we already
// had are unread, a channel's first fetch is not news.
func (st *Store) writePosts(ctx context.Context, t *storeTx, cli *whatsmeow.Client, jid types.JID, posts []*types.NewsletterMessage) {
	key := jid.String()
	before := t.messageCount(key)
	for _, p := range posts {
		if p.Message == nil {
			continue
		}
		e := (&events.Message{Info: types.MessageInfo{MessageSource: types.MessageSource{Chat: jid, Sender: jid},
			ID: p.MessageID, ServerID: p.MessageServerID, Timestamp: p.Timestamp, Type: p.Type}, RawMessage: p.Message}).UnwrapRaw()
		st.apply(ctx, t, cli, key, e, false)
	}
	if n := t.messageCount(key) - before; before > 0 && n > 0 {
		t.addUnread(key, n)
	}
}

func (t *storeTx) messageCount(chat string) int {
	var n int
	t.tx.QueryRow("SELECT COUNT(*) FROM messages WHERE chat = ?", chat).Scan(&n)
	return n
}

func (t *storeTx) channelKeys() []string {
	rows, err := t.tx.Query("SELECT jid FROM chats WHERE kind = ?", chatNewsletter)
	if err != nil {
		t.log.Warnf("channels: %v", err)
		return nil
	}
	defer rows.Close()
	var keys []string
	for rows.Next() {
		var k string
		if rows.Scan(&k) == nil {
			keys = append(keys, k)
		}
	}
	return keys
}

func (s *Session) handleChannelsSync(json.RawMessage) (any, error) {
	cli, err := s.ready()
	if err != nil {
		return nil, err
	}
	go func() { s.photos.add(s.store.syncChannels(cli)...) }()
	return nil, nil
}

func (s *Session) handleChannelUnfollow(req json.RawMessage) (any, error) {
	var r struct{ Chat string }
	json.Unmarshal(req, &r)
	cli, jid, err := s.linked(r.Chat)
	if err != nil {
		return nil, err
	}
	if jid.Server != types.NewsletterServer {
		return nil, &Error{"bad_chat", "not a channel: " + r.Chat}
	}
	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	if err := cli.UnfollowNewsletter(ctx, jid); err != nil {
		return nil, err
	}
	s.store.ops <- func(t *storeTx) { t.clearChat(r.Chat, true) }
	return nil, nil
}

type channelInfo struct {
	Name        string `json:"name"`
	Description string `json:"description"`
	Followers   int    `json:"followers"`
	Picture     string `json:"picture"`
}

func (s *Session) handleChannelInfo(req json.RawMessage) (any, error) {
	var r struct{ Chat string }
	json.Unmarshal(req, &r)
	cli, jid, err := s.linked(r.Chat)
	if err != nil {
		return nil, err
	}
	if jid.Server != types.NewsletterServer {
		return nil, &Error{"bad_chat", "not a channel: " + r.Chat}
	}
	ctx, cancel := context.WithTimeout(context.Background(), netTimeout)
	defer cancel()
	meta, err := cli.GetNewsletterInfo(ctx, jid)
	if err != nil {
		return nil, err
	}
	if meta == nil {
		return nil, &Error{"not_found", "no such channel: " + r.Chat}
	}
	t := meta.ThreadMeta
	return channelInfo{t.Name.Text, t.Description.Text, t.SubscriberCount, s.photos.full(jid)}, nil
}

func registerChannels(srv *Server, s *Session) {
	srv.Handle("channels.sync", s.handleChannelsSync)
	srv.Handle("channel.unfollow", s.handleChannelUnfollow)
	srv.Handle("channel.info", s.handleChannelInfo)
}
