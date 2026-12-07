package main

import (
	"context"
	"encoding/json"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"github.com/polymorfa/hypermeow/types"
	waLog "github.com/polymorfa/hypermeow/util/log"
	"github.com/purpshell/meowcaller"
)

// liveCall is the part of meowcaller's *Call used here, so tests can fake one.
type liveCall interface {
	ID() string
	Peer() types.JID
	State() meowcaller.CallPhase
	Answer() error
	Reject() error
	Hangup() error
	OnStateChange(func(meowcaller.CallPhase))
	OnEnd(func(reason string))
	Play(meowcaller.AudioSource) *meowcaller.Player
	Receive(meowcaller.AudioSink)
	IsVideo() bool
	IsSendingVideo() bool
	IsReceivingVideo() bool
	StartVideo() error
	AcceptVideo() error
	StopVideo() error
	SetVideoOrientation(o int) error
	ReceiveVideo(meowcaller.VideoSink)
	SendVideoWithDuration(au []byte, d time.Duration) error
	OnVideoState(func(meowcaller.VideoState))
	OnVideoKeyframeRequest(func())
	// GroupState's group JID is empty for an ad-hoc group call.
	GroupState() (meowcaller.GroupCallState, bool)
	OnGroupState(func(meowcaller.GroupCallState))
	OnParticipantVideoFrame(func(meowcaller.ParticipantVideoFrame))
	RequestParticipantKeyframe(ssrc uint32) error
}

// callState is the live call. Calls.mu guards it, except link.
type callState struct {
	call         liveCall // nil while an outgoing offer is going out
	id           string
	chat         string // the chats.db key of the person, or of the group
	group        bool   // a group call: chat is the group's key
	name         string // for the Hub item and a new chat
	by           string // a group call's starter, by name (incoming)
	out          bool
	offer        int64  // unix seconds: the row's ts
	state        string // the last state sent
	since        int64  // unix ms of "active"
	reconnecting bool   // meowcaller is restoring the media link
	lostAt       time.Time
	answering    bool
	forced       string        // the reason to end with, whatever meowcaller says (offline)
	ring         chan struct{} // the ringtone, nil once silenced
	item         bool          // the Hub item is up
	ended        bool
	mic          *micSource
	link         atomic.Pointer[audioLink]
	vid          videoState
	picture      string // the chat's full-size picture, "" until fetched or when none

	roster     []meowcaller.GroupCallParticipant // the group call's people, us left out
	names      map[types.JID]string              // looked up once per call
	photos     map[types.JID]string              // pictures' paths, "" when none
	asked      map[types.JID]bool                // a lookup is running or done
	peopleSent string                            // the people last sent, to send only changes
	tiles      tileState
}

// Calls owns the live call. The seams are what Session fills in; tests fill their own.
type Calls struct {
	st  *Store
	srv *Server
	log waLog.Logger

	// ready checks that a call to chat can be placed and gives the person's name.
	ready func(chat string) (name string, err error)
	// dial places the call; members, for a group, are the people rung.
	dial func(ctx context.Context, target string, video bool, members []string) (liveCall, error)
	// resolve is the chats.db key and the name of a caller.
	resolve func(peer types.JID) (key, name string)
	// photo is the small picture's path for a person's chat key, "" when none.
	photo func(key string) string
	// picture is a chat's full-size picture's path, "" when none; it may ask the network.
	picture func(chat string) string
	// chatName is the name chats.db holds for a chat, "" if none.
	chatName func(chat string) string
	// isSelf is whether a jid (a LID or a number) is our own account's.
	isSelf func(types.JID) bool

	mu  sync.Mutex
	cur *callState
}

func newCalls(st *Store, srv *Server, log waLog.Logger) *Calls {
	c := &Calls{st: st, srv: srv, log: log}
	srv.afterHello = c.helloEvent
	srv.audio = c.attachAudio
	srv.video = c.attachVideo
	srv.Handle("call.start", c.handleStart)
	srv.Handle("call.answer", c.handleAnswer)
	srv.Handle("call.reject", c.handleReject)
	srv.Handle("call.hangup", c.handleHangup)
	srv.Handle("call.silence", c.handleSilence)
	srv.Handle("call.video", c.handleVideo)
	srv.Handle("call.tiles", c.handleTiles)
	return c
}

func registerSimCalls(srv *Server) {
	srv.Handle("call.start", func(json.RawMessage) (any, error) {
		return nil, &Error{"simulated", "the simulated account has no calls"}
	})
	for _, cmd := range []string{"call.answer", "call.reject", "call.hangup", "call.silence", "call.video", "call.tiles"} {
		srv.Handle(cmd, func(json.RawMessage) (any, error) { return nil, &Error{"not_found", "no such live call"} })
	}
}

// callReason maps meowcaller's end reason to the contract's. Raw values: "rejected", "hangup",
// "server:<code>", "offer_failed", or WhatsApp's terminate reason ("accepted_elsewhere", "" for a
// plain hang-up); the rest are guessed by substring.
func callReason(raw string) string {
	r := strings.ToLower(raw)
	switch {
	case r == "" || r == "hangup":
		return "hangup"
	case strings.Contains(r, "elsewhere"):
		return "elsewhere"
	case strings.Contains(r, "reject") || strings.Contains(r, "declin"):
		return "declined"
	case strings.Contains(r, "busy"):
		return "busy"
	case strings.Contains(r, "timeout") || strings.Contains(r, "no_answer") || strings.Contains(r, "unanswered"):
		return "no_answer"
	}
	return "failed"
}

// callPhase is the state a meowcaller phase shows, "" for the ones that show nothing.
func callPhase(p meowcaller.CallPhase, out bool) string {
	switch p {
	case meowcaller.CallPhaseCalling:
		return "calling"
	case meowcaller.CallPhaseRinging:
		if out {
			return "calling" // the peer's phone rings: still the offer going out
		}
		return "ringing"
	case meowcaller.CallPhaseConnecting:
		return "connecting"
	case meowcaller.CallPhaseActive:
		return "active"
	}
	return ""
}

// body is the `call` event. Call it with c.mu held.
func (cs *callState) body(reason string) map[string]any {
	m := map[string]any{"id": cs.id, "chat": cs.chat, "out": cs.out, "state": cs.state,
		"reason": reason, "since": cs.since, "reconnecting": cs.reconnecting, "group": cs.group, "by": cs.by, "picture": cs.picture}
	cs.videoBody(m)
	if cs.group {
		p := cs.people()
		b, _ := json.Marshal(p)
		m["people"], cs.peopleSent = p, string(b)
	}
	return m
}

// people is the event's people in roster order: a "" name or photo is not looked up yet or none,
// tile -1 is none. Call it with c.mu held.
func (cs *callState) people() []map[string]any {
	out := make([]map[string]any, 0, len(cs.roster))
	for _, p := range cs.roster {
		j := p.JID.ToNonAD()
		out = append(out, map[string]any{"name": cs.names[p.JID], "photo": cs.photos[p.JID], "connected": p.State == "connected",
			"jid": j.String(), "video": cs.tiles.sending(j), "tile": cs.tiles.tileOf(j)})
	}
	return out
}

// helloEvent is the live call, for the UI that just said hello.
func (c *Calls) helloEvent() (string, map[string]any) {
	c.mu.Lock()
	defer c.mu.Unlock()
	if cs := c.cur; cs != nil && cs.call != nil && !cs.ended && cs.state != "" {
		return "call", cs.body("")
	}
	return "", nil
}

func (c *Calls) get(req json.RawMessage) (*callState, error) {
	var r struct{ ID string }
	json.Unmarshal(req, &r)
	c.mu.Lock()
	defer c.mu.Unlock()
	if cs := c.cur; cs != nil && cs.call != nil && !cs.ended && cs.id == r.ID && r.ID != "" {
		return cs, nil
	}
	return nil, &Error{"not_found", "no such live call"}
}

func isGroupKey(chat string) bool {
	jid, err := types.ParseJID(chat)
	return err == nil && jid.Server == types.GroupServer
}

func (c *Calls) handleStart(req json.RawMessage) (any, error) {
	var r struct {
		Chat    string
		Video   bool
		Members []string
	}
	json.Unmarshal(req, &r)
	group := isGroupKey(r.Chat)
	if group {
		if len(r.Members) < 2 || len(r.Members) > 31 {
			return nil, &Error{"bad_request", "a group call rings 2 to 31 members"}
		}
	} else {
		r.Members = nil
	}
	name, err := c.ready(r.Chat)
	if err != nil {
		return nil, err
	}
	cs := &callState{chat: r.Chat, group: group, name: name, out: true, offer: time.Now().Unix()}
	cs.vid.f.video = r.Video
	c.mu.Lock()
	if c.cur != nil {
		c.mu.Unlock()
		return nil, &Error{"busy", "a call is live"}
	}
	c.cur = cs
	c.mu.Unlock()

	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	call, err := c.dial(ctx, r.Chat, r.Video, r.Members)
	if err != nil {
		c.mu.Lock()
		if c.cur == cs {
			c.cur = nil
		}
		c.mu.Unlock()
		c.log.Warnf("call to %s: %v", r.Chat, err)
		return nil, err
	}
	c.mu.Lock()
	if cs.ended { // the link dropped while the offer went out
		c.mu.Unlock()
		call.Hangup()
		return nil, &Error{"offline", "the connection to WhatsApp dropped"}
	}
	cs.call, cs.id = call, call.ID()
	c.hook(cs)
	c.mu.Unlock()
	// Phases that passed before the callbacks were hooked.
	if call.State() == meowcaller.CallPhaseEnded {
		c.finish(cs, "offer_failed")
	} else {
		c.phase(cs, call.State())
	}
	return map[string]string{"id": cs.id}, nil
}

func (c *Calls) handleAnswer(req json.RawMessage) (any, error) {
	cs, err := c.get(req)
	if err != nil {
		return nil, err
	}
	var r struct{ Video *bool } // absent: answered as offered
	json.Unmarshal(req, &r)
	c.mu.Lock()
	cs.answering = true
	cs.vid.voiceOnly = r.Video != nil && !*r.Video
	c.mu.Unlock()
	if err := cs.call.Answer(); err != nil {
		c.mu.Lock()
		cs.answering, cs.vid.voiceOnly = false, false
		c.mu.Unlock()
		return nil, err
	}
	return nil, nil
}

func (c *Calls) handleReject(req json.RawMessage) (any, error) {
	cs, err := c.get(req)
	if err != nil {
		return nil, err
	}
	// A call of ours isn't rejected but hung up.
	if cs.out {
		return nil, c.endNow(cs, cs.call.Hangup, "hangup")
	}
	return nil, c.endNow(cs, cs.call.Reject, "rejected")
}

func (c *Calls) handleHangup(req json.RawMessage) (any, error) {
	cs, err := c.get(req)
	if err != nil {
		return nil, err
	}
	return nil, c.endNow(cs, cs.call.Hangup, "hangup")
}

// endNow: meowcaller finishes the call before it sends, so a failed send is logged, not returned.
// finish also runs here, for a call meowcaller no longer knows.
func (c *Calls) endNow(cs *callState, end func() error, raw string) error {
	if err := end(); err != nil {
		c.log.Warnf("call %s: ending: %v", cs.id, err)
	}
	c.finish(cs, raw)
	return nil
}
