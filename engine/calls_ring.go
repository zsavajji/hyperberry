package main

import (
	"encoding/json"
	"os"
	"strings"
	"sync"
	"time"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

const (
	// ringMax ends the ringtone whatever happens: WhatsApp stops ringing sooner.
	ringMax = 60 * time.Second
	// fallbackRing is the stock ringtone.
	fallbackRing = "/usr/share/sounds/notification_phone_ringer.wav"
)

// ringPPS is the Phone app's notification settings, whose tone is the phone's ringtone; notifyStatus
// and notifyGlobal say whether the phone's mode lets a call ring. All readable by apps.
var (
	ringPPS      = "/pps/services/notify/settings/cat.phone"
	notifyStatus = "/pps/services/notify/status"
	notifyGlobal = "/pps/services/notify/settings/global"
)

// ringStart plays the file until stop is called; a no-op off QNX.
var ringStart = startRing

// ppsValue is key's value in a PPS object ("key:type:value" lines, the type often empty), "" when
// the object or the key is missing.
func ppsValue(path, key string) string {
	b, err := os.ReadFile(path)
	if err != nil {
		return ""
	}
	for _, line := range strings.Split(string(b), "\n") {
		if k, rest, ok := strings.Cut(line, ":"); ok && k == key {
			if _, v, ok := strings.Cut(rest, ":"); ok {
				return v
			}
		}
	}
	return ""
}

// ringFile is the phone's ringtone as the Phone app's settings name it, "" when unset. It isn't
// checked here: the engine can't see into the tones' folder, mm-renderer can and refuses a missing one.
func ringFile(pps string) string { return ppsValue(pps, "tone") }

// ringAllowed: the notify status says sound::off in Silent, Vibrate, Alerts off and the like, which
// must not ring; Phone only still rings calls. Unreadable, it rings. The Hub item follows the mode itself.
func ringAllowed(status, global string) bool {
	return ppsValue(global, "modeid") == "phoneonly" || ppsValue(status, "sound") != "off"
}

// playRing starts the first tone that plays: the one chosen in Settings, the phone's own, the stock
// one. mm-renderer refuses a missing file, so a deleted one falls through. "" is skipped.
func playRing(start func(string) (func(), error), log waLog.Logger, files ...string) (stop func()) {
	for _, file := range files {
		if file == "" {
			continue
		}
		stop, err := start(file)
		if err == nil {
			log.Infof("ringtone %s", file)
			return stop
		}
		log.Warnf("ringtone %q: %v", file, err)
	}
	return nil
}

// itemWait: the Hub item waits this long for the ringtone to start, no longer: it is how a call is answered from another app.
const itemWait = time.Second

// startRing begins the ringtone, then the Hub item: the item's alert has a sound of its own, which was heard before the
// ringtone when the item came first. With the app on screen the call screen shows, and there is no alert. Call it with c.mu held.
func (c *Calls) startRing(cs *callState) {
	cs.ring = make(chan struct{})
	cs.item = true
	var once sync.Once
	item := func() {
		once.Do(func() {
			c.mu.Lock()
			defer c.mu.Unlock()
			if cs.item { // it still rings: stopRing would have to take the item out again
				c.st.nt.callRing(cs.chat, cs.name, cs.offer, cs.group, !c.st.ui.appShown())
			}
		})
	}
	late := time.AfterFunc(itemWait, item)
	// Read here: the goroutine may outlive a test's swap.
	start, pps, status, global, chosen := ringStart, ringPPS, notifyStatus, notifyGlobal, c.st.nt.ringtone()
	go func(done <-chan struct{}) {
		defer late.Stop()
		if !ringAllowed(status, global) {
			item()
			c.log.Infof("ringtone: off, the phone's notification mode has no sound")
			return
		}
		stop := playRing(start, c.log, chosen, ringFile(pps), fallbackRing)
		item()
		if stop == nil {
			return
		}
		select {
		case <-done:
		case <-time.After(ringMax):
		}
		stop()
	}(cs.ring)
}

// silenceRing ends the ringtone only: the Hub item and the ringing state stay (call.silence).
// Call it with c.mu held.
func (c *Calls) silenceRing(cs *callState) {
	if cs.ring != nil {
		close(cs.ring)
		cs.ring = nil
	}
}

// stopRing ends the ringtone and takes the Hub item out. Call it with c.mu held.
func (c *Calls) stopRing(cs *callState) {
	c.silenceRing(cs)
	if cs.item {
		cs.item = false
		c.st.nt.callEnd(cs.chat)
	}
}

func (c *Calls) handleSilence(req json.RawMessage) (any, error) {
	cs, err := c.get(req)
	if err != nil {
		return nil, err
	}
	c.mu.Lock()
	defer c.mu.Unlock()
	if cs.state == "ringing" {
		c.silenceRing(cs)
	}
	return nil, nil
}
