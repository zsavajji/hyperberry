package main

import (
	"bytes"
	"encoding/json"
	"os"
	"strings"
	"time"
)

// Kept in prefs.json: the engine reads it itself, since it notifies and words previews while the
// UI is closed. A nil field was never set.
type prefs struct {
	NotifyPreview *bool   `json:"notifyPreview,omitempty"`
	MediaOnMobile *bool   `json:"mediaOnMobile,omitempty"`
	AutoPhoto     *bool   `json:"autoPhoto,omitempty"`
	AutoAudio     *bool   `json:"autoAudio,omitempty"`
	AutoVideo     *bool   `json:"autoVideo,omitempty"`
	AutoDoc       *bool   `json:"autoDoc,omitempty"`
	Language      *string `json:"language,omitempty"`
	CacheMB       *int    `json:"cacheMB,omitempty"`
	CloudflareDNS *bool   `json:"cloudflareDNS,omitempty"` // off until set: the network's own DNS
	HubDeleteChat *bool   `json:"hubDeleteChat,omitempty"` // off until set: the Hub's Delete takes only the item
	Ringtone      *string `json:"ringtone,omitempty"`      // a tone's path; "" or unset is the phone's own ringtone
	// google, deepl or libre; google until set.
	TranslateProvider *string `json:"translateProvider,omitempty"`
	DeeplKey          *string `json:"deeplKey,omitempty"`
	GoogleKey         *string `json:"googleKey,omitempty"` // Google with a key is the official Cloud Translation API
	LibreURL          *string `json:"libreURL,omitempty"`
	LibreKey          *string `json:"libreKey,omitempty"`
}

func (n *Notifier) notifyPreview() bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.prefs.NotifyPreview == nil || *n.prefs.NotifyPreview
}

func (n *Notifier) ringtone() string {
	n.mu.Lock()
	defer n.mu.Unlock()
	if n.prefs.Ringtone == nil {
		return ""
	}
	return *n.prefs.Ringtone
}

func (n *Notifier) hubDeletesChat() bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.prefs.HubDeleteChat != nil && *n.prefs.HubDeleteChat
}

func (n *Notifier) mediaOnMobile() bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.prefs.MediaOnMobile == nil || *n.prefs.MediaOnMobile
}

// A sticker always downloads: it is small, and the chat fetches it as it draws it. Anything else
// has no file.
func (n *Notifier) autoDownload(kind int) bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	switch kind {
	case msgPhoto:
		return n.prefs.AutoPhoto == nil || *n.prefs.AutoPhoto
	case msgVoice, msgAudio:
		return n.prefs.AutoAudio == nil || *n.prefs.AutoAudio
	case msgVideo:
		return n.prefs.AutoVideo != nil && *n.prefs.AutoVideo
	case msgDoc:
		return n.prefs.AutoDoc != nil && *n.prefs.AutoDoc
	}
	return kind == msgSticker
}

// cacheLimit is what data/cache/ may hold, in bytes.
func (n *Notifier) cacheLimit() int64 {
	n.mu.Lock()
	defer n.mu.Unlock()
	if n.prefs.CacheMB == nil {
		return cacheDefaultMB << 20
	}
	return int64(*n.prefs.CacheMB) << 20
}

func (n *Notifier) translateSettings() (ts transSettings, lang string) {
	n.mu.Lock()
	defer n.mu.Unlock()
	ts.provider = "google"
	if p := n.prefs.TranslateProvider; p != nil {
		ts.provider = *p
	}
	if n.prefs.DeeplKey != nil {
		ts.deeplKey = *n.prefs.DeeplKey
	}
	if n.prefs.GoogleKey != nil {
		ts.googleKey = *n.prefs.GoogleKey
	}
	if n.prefs.LibreURL != nil {
		ts.libreURL = *n.prefs.LibreURL
	}
	if n.prefs.LibreKey != nil {
		ts.libreKey = *n.prefs.LibreKey
	}
	if n.prefs.Language != nil {
		lang = *n.prefs.Language
	}
	return ts, lang
}

// langChanged is true when the language differs from the stored one, so the previews need wording
// again. changed is false when prefs.json already holds what the request leaves: nothing is written.
func (n *Notifier) setPrefs(req json.RawMessage) (langChanged, changed bool, err error) {
	var r prefs
	if json.Unmarshal(req, &r) != nil || r.NotifyPreview == nil && r.MediaOnMobile == nil && r.AutoPhoto == nil && r.AutoAudio == nil &&
		r.AutoVideo == nil && r.AutoDoc == nil && r.Language == nil && r.CacheMB == nil && r.CloudflareDNS == nil && r.HubDeleteChat == nil && r.Ringtone == nil &&
		r.TranslateProvider == nil && r.DeeplKey == nil && r.GoogleKey == nil && r.LibreURL == nil && r.LibreKey == nil {
		return false, false, &Error{"bad_request", "prefs.set needs notifyPreview, mediaOnMobile, autoPhoto, autoAudio, autoVideo, autoDoc, language, cacheMB, cloudflareDNS, hubDeleteChat, ringtone, translateProvider, deeplKey, googleKey, libreURL or libreKey"}
	}
	if r.CacheMB != nil && (*r.CacheMB < cacheDefaultMB || *r.CacheMB > cacheMaxMB) {
		return false, false, &Error{"bad_request", "cacheMB is 64 to 512"}
	}
	if p := r.TranslateProvider; p != nil && *p != "google" && *p != "deepl" && *p != "libre" {
		return false, false, &Error{"bad_request", "translateProvider is google, deepl or libre"}
	}
	if r.Ringtone != nil && *r.Ringtone != "" && !strings.HasPrefix(*r.Ringtone, "/") {
		return false, false, &Error{"bad_request", "ringtone is an absolute path, or empty for the phone's"}
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	if r.NotifyPreview != nil {
		n.prefs.NotifyPreview = r.NotifyPreview
	}
	if r.MediaOnMobile != nil {
		n.prefs.MediaOnMobile = r.MediaOnMobile
	}
	if r.AutoPhoto != nil {
		n.prefs.AutoPhoto = r.AutoPhoto
	}
	if r.AutoAudio != nil {
		n.prefs.AutoAudio = r.AutoAudio
	}
	if r.AutoVideo != nil {
		n.prefs.AutoVideo = r.AutoVideo
	}
	if r.AutoDoc != nil {
		n.prefs.AutoDoc = r.AutoDoc
	}
	if r.Language != nil {
		langChanged = n.prefs.Language == nil || *n.prefs.Language != *r.Language
		n.prefs.Language = r.Language
		setLanguage(*r.Language)
	}
	if r.CacheMB != nil {
		n.prefs.CacheMB = r.CacheMB
	}
	if r.HubDeleteChat != nil {
		n.prefs.HubDeleteChat = r.HubDeleteChat
	}
	if r.Ringtone != nil {
		n.prefs.Ringtone = r.Ringtone
	}
	if r.CloudflareDNS != nil {
		n.prefs.CloudflareDNS = r.CloudflareDNS
		useCloudflareDNS(*r.CloudflareDNS)
	}
	if r.TranslateProvider != nil {
		n.prefs.TranslateProvider = r.TranslateProvider
	}
	if r.DeeplKey != nil {
		n.prefs.DeeplKey = r.DeeplKey
	}
	if r.GoogleKey != nil {
		n.prefs.GoogleKey = r.GoogleKey
	}
	if r.LibreURL != nil {
		n.prefs.LibreURL = r.LibreURL
	}
	if r.LibreKey != nil {
		n.prefs.LibreKey = r.LibreKey
	}
	b, _ := json.Marshal(n.prefs)
	if old, rerr := os.ReadFile(n.path); rerr == nil && bytes.Equal(old, b) {
		return langChanged, false, nil
	}
	return langChanged, true, writeAtomic(n.path, b)
}

// Pruning at a prefs.set that changed something is only a walk of the folder, so a limit that came
// down takes effect at once (that is a change).
func (st *Store) handlePrefs(req json.RawMessage) (any, error) {
	langChanged, changed, err := st.nt.setPrefs(req)
	if err == nil && langChanged {
		st.ops <- func(t *storeTx) { t.rewritePreviews() }
	}
	if err == nil && changed {
		go pruneCache(st.srv.dir, st.nt.cacheLimit(), "", time.Now(), st.log)
	}
	return nil, err
}
