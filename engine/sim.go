package main

import (
	"encoding/json"
	"fmt"
	"sync"
	"time"

	"github.com/polymorfa/hypermeow/types"
	waLog "github.com/polymorfa/hypermeow/util/log"
)

// The simulated account: link.* and a made-up account's chats, with nothing sent to WhatsApp, so
// the UI's flows run without linking the real number. scripts/sim.py drives it with sim.*
// requests.
type Sim struct {
	srv   *Server
	store *Store
	log   waLog.Logger

	mu   sync.Mutex
	link string
	qr   string
	code string
	run  int // counts the QR runs, so a stale one stops
	rec  voiceRec
	// syncing is true from sim.link until the seed has committed.
	syncing bool
	blocked map[string]bool
	prof    simProfile
}

// Each made-up QR code lasts as WhatsApp's does: 60 s, then five of 20 s, then the run is over.
// simDelay stands for a round trip to WhatsApp. Tests shorten both.
var (
	simCodes = []time.Duration{60 * time.Second, 20 * time.Second, 20 * time.Second,
		20 * time.Second, 20 * time.Second, 20 * time.Second}
	simDelay = time.Second
	// When a sent message turns sent, delivered and read, from the send.
	simTicks  = [3]time.Duration{500 * time.Millisecond, 1500 * time.Millisecond, 3 * time.Second}
	simTyping = 4 * time.Second
)

const simMe = "390000000000@s.whatsapp.net"

func newSim(srv *Server, st *Store, log waLog.Logger) *Sim {
	s := &Sim{srv: srv, store: st, log: log, link: linkUnlinked}
	st.nt.onLost = func() { go s.hubLost() } // off the notifier: it takes s.mu
	// The account is linked while its chats are in: sim.link writes them, and sim.removed and
	// link.logout empty chats.db, so an engine restart keeps the state with no file to write.
	var n int
	st.db.QueryRow("SELECT count(*) FROM chats").Scan(&n)
	if n > 0 {
		s.link = linkReady
	}
	srv.Handle("link.qr", s.handleQR)
	srv.Handle("link.code", s.handleCode)
	srv.Handle("link.logout", s.handleRemoved)
	srv.Handle("sim.link", s.handleLink)
	srv.Handle("sim.msg", s.handleMsg)
	srv.Handle("sim.removed", s.handleRemoved)
	srv.Handle("sim.typing", s.handleTyping)
	srv.Handle("sim.voice", s.handleVoice)
	srv.Handle("voice.play", s.handleVoicePlay)
	s.registerVoiceSend()
	s.registerSimMedia()
	s.registerSimReact()
	s.registerSimStories()
	s.registerProfile()
	srv.Handle("media.send", s.handleMediaSend)
	srv.Handle("msg.send", s.handleSend)
	srv.Handle("msg.delete", s.handleDelete)
	srv.Handle("msg.edit", s.handleEdit)
	srv.Handle("msg.forward", s.handleForward)
	srv.Handle("msg.star", s.handleStar)
	srv.Handle("chat.read", s.handleRead)
	srv.Handle("chat.set", s.handleChatSet)
	srv.Handle("contact.block", s.handleContactBlock)
	srv.Handle("chat.clear", s.handleChatClear)
	srv.Handle("chat.delete", s.handleChatDelete)
	srv.Handle("chat.export", st.handleExport)
	srv.HandleAsync("msg.translate", st.handleTranslate)
	srv.Handle("chat.open", s.handleOpen)
	srv.Handle("chat.typing", s.handleChatTyping)
	srv.Handle("group.info", s.handleGroupInfo)
	srv.Handle("group.participants", s.handleGroupParticipants)
	srv.Handle("contact.info", s.handleContactInfo)
	srv.Handle("contacts.list", s.handleContacts)
	srv.Handle("contacts.book", s.handleBook)
	srv.Handle("contact.lookup", func(req json.RawMessage) (any, error) {
		n, err := lookupPhone(req)
		if err != nil {
			return nil, err
		}
		return map[string]string{"jid": n + "@s.whatsapp.net", "name": "+" + n}, nil
	})
	srv.Handle("chat.close", s.handleLogged)
	srv.Handle("ui.state", s.handleUIState)
	return s
}

func (s *Sim) hello() any {
	s.mu.Lock()
	defer s.mu.Unlock()
	return s.store.nt.hubLost(s.body(), true)
}

func (s *Sim) hubLost() {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.store.nt.told.Add(int32(s.srv.Emit("link", s.body())))
}

func (s *Sim) body() map[string]any {
	b := s.store.nt.hubLost(map[string]any{"state": s.link, "conn": "offline", "memMB": memMB}, false)
	if s.syncing {
		b["syncing"] = true
	}
	switch s.link {
	case linkQR:
		b["qr"] = s.qr
	case linkCode:
		b["code"] = s.code
	case linkReady:
		b["conn"], b["me"], b["name"] = "ready", simMe, "Sim"
	}
	return b
}

// Call it with s.mu held.
func (s *Sim) setLink(state string) {
	s.link = state
	s.srv.Emit("link", s.body())
}

// startQR starts a run of made-up codes; a code run out goes back to unlinked. Call it with
// s.mu held.
func (s *Sim) startQR() {
	s.run++
	run, codes := s.run, simCodes
	go func() {
		for i, d := range codes {
			s.mu.Lock()
			if run != s.run {
				s.mu.Unlock()
				return
			}
			s.qr = fmt.Sprintf("hyperberry-sim,%d,%d", run, i)
			if s.link != linkCode {
				s.setLink(linkQR)
			}
			s.mu.Unlock()
			time.Sleep(d)
		}
		s.mu.Lock()
		defer s.mu.Unlock()
		if run == s.run {
			s.run++
			s.qr, s.code = "", ""
			s.setLink(linkUnlinked)
		}
	}()
}

func (s *Sim) linked() bool {
	return s.link == linkReady || s.link == linkLinking
}

func (s *Sim) handleQR(json.RawMessage) (any, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.linked() {
		return nil, &Error{"linked", "this device is already linked"}
	}
	if s.qr == "" {
		s.startQR()
		return nil, nil // the codes come as link events
	}
	return map[string]string{"qr": s.qr}, nil
}

func (s *Sim) handleCode(req json.RawMessage) (any, error) {
	var r struct{ Phone string }
	json.Unmarshal(req, &r)
	if _, err := pairDigits(r.Phone); err != nil {
		return nil, err
	}
	time.Sleep(simDelay)
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.linked() {
		return nil, &Error{"linked", "this device is already linked"}
	}
	s.qr, s.code = "", ""
	s.setLink(linkUnlinked)
	s.startQR()
	s.code = "SIMU-LATE"
	s.setLink(linkCode)
	return map[string]string{"code": s.code}, nil
}

func (s *Sim) handleLink(json.RawMessage) (any, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.link != linkQR && s.link != linkCode {
		return nil, &Error{"bad_state", "nothing to accept: the linking page shows no code"}
	}
	s.run++ // ends the codes
	s.qr, s.code = "", ""
	s.store.clear()
	s.syncing = true
	s.setLink(linkLinking)
	delay := simDelay
	go func() {
		time.Sleep(delay)
		s.mu.Lock()
		defer s.mu.Unlock()
		if s.link == linkLinking {
			s.setLink(linkReady)
			s.seed()
			s.store.afterCommit(func() { go s.endSync() }) // off the writer: endSync takes s.mu
		}
	}()
	return nil, nil
}

func (s *Sim) handleRemoved(json.RawMessage) (any, error) {
	s.mu.Lock()
	defer s.mu.Unlock()
	s.run++
	s.qr, s.code = "", ""
	s.store.clear()
	s.syncing = false
	s.setLink(linkUnlinked)
	return nil, nil
}

func (s *Sim) endSync() {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.syncing {
		s.syncing = false
		s.setLink(s.link)
		s.store.nt.link()
	}
}

func (s *Sim) seed() {
	now := time.Now()
	s.store.ops <- func(t *storeTx) {
		for i, c := range simChats {
			for _, h := range simHistory(i, now) {
				s.seedMedia(&h)
				t.insertMessage(h)
			}
			m := msgRow{Chat: c.jid, ID: fmt.Sprintf("SIMSEED%d", i), TS: now.Add(-c.ago).Unix(), Out: c.out,
				State: c.state, SenderName: c.sender, Kind: c.kind, Text: c.text, Duration: c.secs}
			s.seedMedia(&m)
			if !c.out {
				m.State = stateRead
			}
			if c.sender != "" {
				m.Sender = simMember(c.sender)
			}
			if c.kind == msgText && c.text == "" {
				m.Deleted = true
			}
			j, _ := types.ParseJID(c.jid)
			t.ensureChat(c.jid, chatKind(j))
			t.setName(c.jid, c.name)
			t.insertMessage(m)
			p := chatPreview(m)
			if m.Deleted {
				p = "This message was deleted"
			}
			t.setLast(c.jid, m.TS, p, m.Out, m.State)
			muted := int64(0)
			if c.muted > 0 {
				muted = now.Add(time.Duration(c.muted) * time.Hour).Unix()
			} else if c.muted < 0 {
				muted = muteForever
			}
			t.setFlags(c.jid, c.unread, muted, c.pinned, c.archived)
		}
		seedReactions(t, now)
	}
}

func (s *Sim) ready() error {
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.link != linkReady {
		return &Error{"unlinked", "the simulated account isn't linked"}
	}
	return nil
}

func (s *Sim) chat(key string) (types.JID, error) {
	if err := s.ready(); err != nil {
		return types.EmptyJID, err
	}
	jid, err := types.ParseJID(key)
	if err != nil || jid.IsEmpty() {
		return types.EmptyJID, &Error{"bad_chat", "not a chat key: " + key}
	}
	return jid, nil
}

func simIndex(jid string) int {
	for i, c := range simChats {
		if c.jid == jid {
			return i
		}
	}
	return -1
}

func (s *Sim) handleLogged(req json.RawMessage) (any, error) {
	s.log.Infof("sim: %s", req)
	return nil, nil
}

func (s *Sim) handleUIState(req json.RawMessage) (any, error) {
	var r struct {
		Fullscreen bool
		OpenChat   string
		UI         string
	}
	json.Unmarshal(req, &r)
	s.store.ui.set(r.UI, r.Fullscreen, r.OpenChat)
	return s.handleLogged(req)
}
