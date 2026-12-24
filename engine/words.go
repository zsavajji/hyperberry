package main

import (
	"strings"
	"sync/atomic"
)

// italian is every word the engine writes into a preview or the Hub, keyed by its English form;
// the strings the UI shares come from hyperberry_it.ts and must match.
var italian = map[string]string{
	"Photo": "Foto", "Video": "Video", "Location": "Posizione", "Contact": "Contatto",
	"Poll": "Sondaggio", "Event": "Evento", "Group invite": "Invito al gruppo",
	"Voice message": "Messaggio vocale", "Audio": "Audio", "Sticker": "Sticker", "Document": "Documento",
	"You": "Tu", "This message was deleted": "Questo messaggio è stato eliminato",
	"New message": "Nuovo messaggio", "Message": "Messaggio",
	"Voice call": "Chiamata vocale", "Video call": "Videochiamata",
	"Incoming voice call": "Chiamata vocale in arrivo", "Incoming group voice call": "Chiamata vocale di gruppo in arrivo",
	"Outgoing voice call": "Chiamata vocale in uscita", "Outgoing video call": "Videochiamata in uscita", "Incoming video call": "Videochiamata in arrivo",
	"Missed voice call": "Chiamata vocale persa", "Missed video call": "Videochiamata persa",
	"Pinned a message": "Ha fissato un messaggio", "Unpinned a message": "Ha tolto un messaggio fissato",
	"View once message": "Messaggio visualizzabile una volta", "Message on your phone": "Messaggio sul tuo telefono",
}

// words is nil for English. Atomic: the writer and the notifier read it while prefs.set changes it.
var words atomic.Pointer[map[string]string]

func setLanguage(lang string) {
	if strings.HasPrefix(lang, "it") {
		words.Store(&italian)
	} else {
		words.Store(nil)
	}
}

func word(s string) string {
	if m := words.Load(); m != nil {
		if w, ok := (*m)[s]; ok {
			return w
		}
	}
	return s
}
