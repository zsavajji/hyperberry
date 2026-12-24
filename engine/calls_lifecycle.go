package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"runtime/pprof"
	"strings"
	"time"

	waBinary "github.com/polymorfa/hypermeow/binary"
	"github.com/polymorfa/hypermeow/types"
	"github.com/polymorfa/hypermeow/types/events"
	"github.com/purpshell/meowcaller"
)

// hook puts our callbacks and the audio on the call. Call it with c.mu held.
func (c *Calls) hook(cs *callState) {
	cs.mic = &micSource{}
	cs.call.Play(cs.mic)
	cs.call.Receive(linkSink{cs})
	c.hookVideo(cs)
	cs.call.OnStateChange(func(p meowcaller.CallPhase) { c.phase(cs, p) })
	cs.call.OnEnd(func(raw string) { c.finish(cs, raw) })
	if cs.group {
		cs.names, cs.photos, cs.asked = map[types.JID]string{}, map[types.JID]string{}, map[types.JID]bool{}
		cs.tiles = tileState{stale: videoStale, senders: map[types.JID]*sender{}}
		// On its own goroutine: meowcaller replays the roster inline on the registering goroutine,
		// and roster takes c.mu, which hook's caller holds. The replay is the latest roster, so
		// registering late misses nothing.
		go cs.call.OnGroupState(func(gs meowcaller.GroupCallState) { c.roster(cs, gs) })
	}
	if c.picture != nil {
		go c.fetchPicture(cs)
	}
}

// fetchPicture runs off the lock (it may ask the network) and sends the event again; the call
// screen shows the preview until then.
func (c *Calls) fetchPicture(cs *callState) {
	p := c.picture(cs.chat)
	c.mu.Lock()
	defer c.mu.Unlock()
	if p == "" || cs.ended || c.cur != cs {
		return
	}
	cs.picture = p
	if cs.state != "" {
		c.srv.Emit("call", cs.body(""))
	}
}

// roster follows who is in a group call and who is only rung. Names are looked up once per call,
// off meowcaller's goroutine (a lookup may ask the network).
func (c *Calls) roster(cs *callState, gs meowcaller.GroupCallState) {
	c.mu.Lock()
	if cs.ended || c.cur != cs {
		c.mu.Unlock()
		return
	}
	cs.roster = nil
	var look []types.JID
	for _, p := range gs.Participants {
		if c.isSelf(p.JID) {
			continue
		}
		cs.roster = append(cs.roster, p)
		if !cs.asked[p.JID] {
			cs.asked[p.JID] = true
			look = append(look, p.JID)
		}
	}
	c.sendPeople(cs)
	c.mu.Unlock()
	for _, j := range look {
		go func(j types.JID) {
			key, name := c.resolve(j)
			photo := ""
			if c.photo != nil {
				photo = c.photo(key)
			}
			c.mu.Lock()
			defer c.mu.Unlock()
			cs.names[j], cs.photos[j] = name, photo
			if !cs.ended && c.cur == cs {
				c.sendPeople(cs)
			}
		}(j)
	}
}

// sendPeople re-sends the event if the people changed. Before the first state nothing is sent:
// the first phase event carries them. Call it with c.mu held.
func (c *Calls) sendPeople(cs *callState) {
	if b, _ := json.Marshal(cs.people()); cs.state != "" && string(b) != cs.peopleSent {
		c.srv.Emit("call", cs.body(""))
	}
}

// offer: a second incoming call while one is live is rejected at once and logged as missed.
func (c *Calls) offer(call liveCall) {
	c.mu.Lock()
	busy := c.cur != nil
	c.mu.Unlock()
	if busy {
		go c.turnAway(call)
		return
	}
	key, name, by, group := c.whose(call)
	cs := &callState{call: call, id: call.ID(), chat: key, group: group, name: name, by: by, offer: time.Now().Unix()}
	c.mu.Lock()
	if c.cur != nil {
		c.mu.Unlock()
		go c.turnAway(call)
		return
	}
	c.cur = cs
	c.hook(cs)
	c.mu.Unlock()
	c.log.Infof("call %s: incoming from %s", cs.id, key)
	c.phase(cs, meowcaller.CallPhaseRinging)
}

// whose is the chat a call belongs in and its name: the group's (by is the starter), else the caller's.
func (c *Calls) whose(call liveCall) (key, name, by string, group bool) {
	if gs, ok := call.GroupState(); ok && !gs.GroupJID.IsEmpty() {
		key = gs.GroupJID.ToNonAD().String()
		_, by = c.resolve(call.Peer())
		return key, c.chatName(key), by, true
	}
	key, name = c.resolve(call.Peer())
	return key, name, "", false
}

// endedOffer: an offer that rang while the engine was off arrives on reconnect marked is_call_ended
// or with a terminate reason; meowcaller drops it, so it is logged here as missed, unless another
// device of ours took it ("elsewhere"). The same call id isn't counted twice.
func (c *Calls) endedOffer(e *events.CallOffer) {
	if e.Data == nil {
		return
	}
	ag := e.Data.AttrGetter()
	reason := ag.OptionalString("terminate_reason")
	if ag.OptionalString("is_call_ended") != "1" && reason == "" {
		return // a live offer: meowcaller's, then offer()
	}
	c.log.Infof("call %s: came over already (%q)", e.CallID, reason)
	if strings.Contains(reason, "elsewhere") {
		return
	}
	c.missedOffer(e)
}

// missedOffer writes the missed call of an offer nobody can answer any more: one that is over
// (endedOffer), or one meowcaller doesn't ring because it waited 30 s or more for us to connect.
func (c *Calls) missedOffer(e *events.CallOffer) {
	peer := e.CallCreator
	if peer.IsEmpty() {
		peer = e.From
	}
	ts := e.Timestamp.Unix()
	if e.Timestamp.IsZero() {
		ts = time.Now().Unix()
	}
	var key, name string
	group := !e.GroupJID.IsEmpty()
	if group {
		key = e.GroupJID.ToNonAD().String()
		name = c.chatName(key)
	} else {
		key, name = c.resolve(peer)
	}
	cs := &callState{id: e.CallID, chat: key, group: group, name: name, offer: ts}
	cs.vid.f.video = hasChild(e.Data, "video")
	c.writeRow(cs, "missed_call", -1, true)
}

func hasChild(n *waBinary.Node, tag string) bool {
	_, ok := n.GetOptionalChildByTag(tag)
	return ok
}

func (c *Calls) turnAway(call liveCall) {
	c.log.Infof("call %s: busy, rejected", call.ID())
	if err := call.Reject(); err != nil {
		c.log.Warnf("call %s: reject: %v", call.ID(), err)
	}
	key, name, _, group := c.whose(call)
	cs := &callState{id: call.ID(), chat: key, group: group, name: name, offer: time.Now().Unix()}
	cs.vid.f.video = call.IsVideo()
	c.writeRow(cs, "missed_call", 0, true)
}

// phase follows meowcaller's phases; the end comes through finish. Reconnecting keeps the state and sets the flag.
func (c *Calls) phase(cs *callState, p meowcaller.CallPhase) {
	re := p == meowcaller.CallPhaseReconnecting
	st := callPhase(p, cs.out)
	if st == "" && !re {
		return
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	if re {
		st = cs.state
	}
	if st == "" || cs.ended || c.cur != cs || (st == cs.state && re == cs.reconnecting) {
		return
	}
	if st != cs.state {
		if st == "ringing" {
			c.startRing(cs)
		} else if cs.state == "ringing" {
			c.stopRing(cs)
		}
		cs.state = st
		if st == "active" {
			cs.since = time.Now().UnixMilli()
			profileCall(c.srv.dir)
			if cs.vid.voiceOnly {
				go c.voiceOnly(cs)
			}
		}
	}
	cs.reconnecting = re
	if re && cs.group {
		at := time.Now()
		cs.lostAt = at
		time.AfterFunc(groupReconnectLimit, func() { c.giveUp(cs, at) })
	}
	c.srv.Emit("call", cs.body(""))
}

// groupReconnectLimit: meowcaller ends a call whose media isn't back within 30 s (its last try may
// run 4 s past), group calls too since 59cb690; this is what is left if it doesn't.
var groupReconnectLimit = 35 * time.Second

// giveUp ends a group call still reconnecting from the loss at at.
func (c *Calls) giveUp(cs *callState, at time.Time) {
	c.mu.Lock()
	still := !cs.ended && c.cur == cs && cs.reconnecting && cs.lostAt.Equal(at)
	if still {
		cs.forced = "failed"
	}
	c.mu.Unlock()
	if !still {
		return
	}
	c.log.Warnf("call %s: group media not back in %s, ending it", cs.id, groupReconnectLimit)
	if cs.call != nil {
		cs.call.Hangup()
	}
	c.finish(cs, "hangup")
}

// profileCall writes the call's CPU profile to data/logs/call.prof, only if that file is already there.
func profileCall(dir string) {
	if f, err := os.OpenFile(filepath.Join(dir, "logs", "call.prof"), os.O_WRONLY|os.O_TRUNC, 0); err == nil {
		pprof.StartCPUProfile(f) // StopCPUProfile writes it; the file is closed with the garbage
	}
}

// finish is idempotent: meowcaller's callback and our own request both come here.
func (c *Calls) finish(cs *callState, raw string) {
	c.mu.Lock()
	if cs.ended {
		c.mu.Unlock()
		return
	}
	cs.ended = true
	if c.cur == cs {
		c.cur = nil
	}
	reason := cs.forced
	if reason == "" {
		reason = callReason(raw)
	}
	pprof.StopCPUProfile()
	c.log.Infof("call %s ended: %s (meowcaller: %q), %d microphone gaps", cs.id, reason, raw, cs.mic.gaps())
	c.stopRing(cs)
	active := cs.since > 0
	secs := 0
	if active {
		secs = int((time.Now().UnixMilli() - cs.since) / 1000)
	}
	cs.state = "ended"
	c.srv.Emit("call", cs.body(reason))
	cs.vid.read(cs) // the sticky "had video", for the row
	link, vlink := cs.link.Swap(nil), cs.vid.link.Swap(nil)
	c.mu.Unlock()
	for _, l := range []*audioLink{link, vlink} {
		if l != nil {
			l.close()
		}
	}

	switch {
	case reason == "elsewhere": // the device that took it has the row
	case active:
		c.writeRow(cs, "call", secs, false)
	case cs.out || cs.answering:
		c.writeRow(cs, "call", -1, false)
	default: // theirs, and never answered, whoever hung up
		c.writeRow(cs, "missed_call", -1, true)
	}
}

// drop ends the live call when the WhatsApp connection is gone or the device unlinked. It hangs up
// off the caller's goroutine: it runs from a session event, and Hangup sends.
func (c *Calls) drop() {
	if c == nil {
		return
	}
	c.mu.Lock()
	cs := c.cur
	if cs != nil {
		cs.forced = "offline"
	}
	c.mu.Unlock()
	if cs == nil {
		return
	}
	go func() {
		if cs.call != nil {
			cs.call.Hangup()
		}
		c.finish(cs, "hangup")
	}()
}

// reconnecting is whether the live call's media link (not the WhatsApp connection) is being restored.
func (c *Calls) reconnecting() bool {
	if c == nil {
		return false
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	return c.cur != nil && c.cur.reconnecting
}

// writeRow writes the call's row as a live message would: a new chat is made, the preview follows,
// a missed call is unread and alerts, through the call's own Hub item. secs < 0 is no duration.
func (c *Calls) writeRow(cs *callState, text string, secs int, missed bool) {
	row := msgRow{Chat: cs.chat, ID: "call-" + cs.id, TS: cs.offer, Out: cs.out, State: stateRead,
		Kind: msgNotice, Text: cs.kind(text)}
	if cs.out {
		row.State = stateSent
	}
	if secs >= 0 {
		b, _ := json.Marshal(map[string]int{"secs": secs})
		row.Extra = string(b)
	}
	c.st.ops <- func(t *storeTx) {
		if !t.hasChat(cs.chat) {
			kind := chatUser
			if isGroupKey(cs.chat) {
				kind = chatGroup
			}
			t.ensureChat(cs.chat, kind)
			t.setName(cs.chat, cs.name)
		}
		fresh := t.insertMessage(row)
		t.setLast(cs.chat, row.TS, chatPreview(row), row.Out, row.State)
		if !fresh {
			return // the same call, told again
		}
		if missed {
			t.addUnread(cs.chat, 1)
		}
		t.hubCall(cs, secs, missed)
	}
}

// isCallID is whether a message id is a call row's: ours alone, never sent to WhatsApp.
func isCallID(id string) bool { return strings.HasPrefix(id, "call-") }
