package main

import (
	"encoding/json"
	"errors"
	"os"
	"strings"
	"time"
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

// startRing begins the ringtone and the Hub item. Call it with c.mu held.
func (c *Calls) startRing(cs *callState) {
	cs.ring = make(chan struct{})
	cs.item = true
	c.st.nt.callRing(cs.chat, cs.name, cs.offer, cs.group)
	// Read here: the goroutine may outlive a test's swap.
	start, pps, status, global := ringStart, ringPPS, notifyStatus, notifyGlobal
	go func(done <-chan struct{}) {
		if !ringAllowed(status, global) {
			c.log.Infof("ringtone: off, the phone's notification mode has no sound")
			return
		}
		file := ringFile(pps)
		var stop func()
		err := errors.New("the phone names no ringtone")
		if file != "" {
			stop, err = start(file)
		}
		if err != nil {
			c.log.Warnf("ringtone %q: %v; the stock one instead", file, err)
			file = fallbackRing
			if stop, err = start(file); err != nil {
				c.log.Warnf("ringtone %s: %v", file, err)
				return
			}
		}
		c.log.Infof("ringtone %s", file)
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
