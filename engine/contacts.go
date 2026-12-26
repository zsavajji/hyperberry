package main

import (
	"context"
	"encoding/json"
	"sort"
	"strings"
	"sync"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/types"
)

type contact struct {
	JID   string `json:"jid"`
	Name  string `json:"name"`
	Photo string `json:"photo,omitempty"`
}

func withPhotos(q *photoQueue, out []contact) {
	ps := make([]participant, len(out))
	for i, c := range out {
		ps[i] = participant{JID: c.JID}
	}
	q.members(ps)
	for i := range out {
		out[i].Photo = ps[i].Photo
	}
}

func registerContacts(srv *Server, s *Session) {
	srv.Handle("contacts.list", s.handleContacts)
	srv.Handle("contacts.book", s.handleBook)
	srv.Handle("contact.lookup", s.handleLookup)
	// After the contact-rows addon was installed: there is a place for our rows now (bookcheck.go).
	srv.Handle("contacts.rows", func(json.RawMessage) (any, error) {
		go s.checkBook(s.client(), false)
		return nil, nil
	})
}

// savedNumbers are numbers as a contact card has them, each with its possible full forms: with its country code when it starts with + or 00,
// else national, tried as the address book's are (candidates).
func savedNumbers(phones []string, own string) (cands []map[string]string) {
	for _, p := range phones {
		p = strings.TrimSpace(p)
		d := bookDigits(p)
		if len(d) < 6 || len(d) > 15 {
			continue
		}
		if strings.HasPrefix(p, "+") || strings.HasPrefix(p, "00") {
			cands = append(cands, map[string]string{d: ""})
		} else if c := (&addressBook{byNumber: map[string]string{d: "-"}}).candidates(own); len(c) > 0 {
			cands = append(cands, c)
		}
	}
	return cands
}

func lookupPhone(req json.RawMessage) (string, error) {
	var r struct{ Phone string }
	json.Unmarshal(req, &r)
	n := strings.Map(func(c rune) rune {
		if c >= '0' && c <= '9' {
			return c
		}
		return -1
	}, r.Phone)
	if len(n) < 6 || len(n) > 15 {
		return "", &Error{"bad_request", "contact.lookup needs a phone number"}
	}
	return n, nil
}

// handleLookup finds the chat of phone, a number with its country code, or of phones, a contact card's
// numbers as they are saved: the first that is on WhatsApp.
func (s *Session) handleLookup(req json.RawMessage) (any, error) {
	var r struct{ Phones []string }
	json.Unmarshal(req, &r)
	n, err := lookupPhone(req)
	if err != nil && len(r.Phones) == 0 {
		return nil, err
	}
	cli := s.client()
	if cli.Store.ID == nil {
		return nil, &Error{"unlinked", "link this device first"}
	}
	tries := []map[string]string{{n: ""}}
	if len(r.Phones) > 0 {
		n = strings.TrimPrefix(strings.TrimSpace(r.Phones[0]), "+")
		if tries = savedNumbers(r.Phones, cli.Store.ID.User); len(tries) == 0 {
			return nil, &Error{"not_on_whatsapp", "+" + n}
		}
	}
	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	for _, try := range tries {
		found, err := bookContacts(try, onWhatsApp, func(phones []string) ([]types.IsOnWhatsAppResponse, error) {
			return cli.IsOnWhatsApp(ctx, phones)
		})
		if err != nil {
			return nil, err
		}
		if len(found) > 0 {
			pn := found[0].PN
			return map[string]string{"jid": contactKey(ctx, cli, pn), "name": displayName(ctx, cli, pn, types.EmptyJID)}, nil
		}
	}
	return nil, &Error{"not_on_whatsapp", "+" + n}
}

// handleBook works unlinked (the UI sends it on every connect); once linked, a changed book renames
// chats and group messages at once. An empty list is taken as the UI's decision. Only counts are
// logged: the book is names and numbers.
func (s *Session) handleBook(req json.RawMessage) (any, error) {
	var r struct {
		Entries []struct {
			bookEntry
			Photo string
		}
	}
	if err := json.Unmarshal(req, &r); err != nil {
		return nil, &Error{"bad_request", "contacts.book needs entries"}
	}
	entries, photos := make([]bookEntry, len(r.Entries)), map[string]string{}
	for i, e := range r.Entries {
		entries[i] = e.bookEntry
		if photos[e.Number] == "" {
			photos[e.Number] = e.Photo
		}
	}
	changed, newPhotos := phoneBook.set(entries), phoneBook.setPhotos(photos)
	s.log.Infof("contact book: %d numbers, changed %v, pictures changed %v", len(r.Entries), changed, newPhotos)
	cli := s.client()
	if cli.Store.ID == nil {
		return nil, nil
	}
	if changed {
		s.store.ops <- func(t *storeTx) { s.store.renameAll(context.Background(), t, cli) }
	}
	if newPhotos {
		s.photos.bookChanged()
	}
	if changed {
		go s.checkBook(cli, true)
	}
	return nil, nil
}

func sortContacts(c []contact) {
	sort.SliceStable(c, func(i, j int) bool {
		return strings.ToLower(c[i].Name) < strings.ToLower(c[j].Name)
	})
}

// savedName is the full name, else the first, else the business name. A push name isn't one:
// everyone who ever wrote to us has it.
func savedName(c types.ContactInfo) string {
	for _, n := range []string{c.FullName, c.FirstName, c.BusinessName} {
		if n != "" {
			return n
		}
	}
	return ""
}

func contactKey(ctx context.Context, cli *whatsmeow.Client, jid types.JID) string {
	if jid.Server == types.DefaultUserServer {
		if lid, err := cli.Store.LIDs.GetLIDForPN(ctx, jid); err == nil && lid.Server == types.HiddenUserServer {
			return lid.ToNonAD().String()
		}
	}
	return jid.String()
}

type phoneName struct {
	PN   types.JID
	Name string
}

// waCache remembers IsOnWhatsApp's answer per number (digits, country code first), an empty JID
// for not registered. onWhatsApp is asked afresh once a day (bookcheck.go) and kept on disk.
type waCache struct {
	mu      sync.Mutex
	seen    map[string]types.JID
	checked time.Time
	path    string
	check   sync.Mutex // one checkBook at a time
}

var onWhatsApp = &waCache{seen: map[string]types.JID{}}

const askBatch = 200

// bookContacts asks (IsOnWhatsApp) only about numbers the cache doesn't know. A failed ask is
// logged by the caller and leaves those numbers out until the next list.
func bookContacts(cands map[string]string, cache *waCache, ask func(phones []string) ([]types.IsOnWhatsAppResponse, error)) ([]phoneName, error) {
	nums := make([]string, 0, len(cands))
	for n := range cands {
		nums = append(nums, n)
	}
	sort.Strings(nums)
	cache.mu.Lock()
	var todo []string
	for _, n := range nums {
		if _, ok := cache.seen[n]; !ok {
			todo = append(todo, n)
		}
	}
	cache.mu.Unlock()
	var err error
	for len(todo) > 0 && err == nil {
		batch := todo[:min(askBatch, len(todo))]
		todo = todo[len(batch):]
		phones := make([]string, len(batch))
		for i, n := range batch {
			phones[i] = "+" + n
		}
		var resp []types.IsOnWhatsAppResponse
		if resp, err = ask(phones); err != nil {
			break
		}
		cache.mu.Lock()
		for _, r := range resp {
			pn := r.PhoneNumber
			if pn.Server != types.DefaultUserServer && r.JID.Server == types.DefaultUserServer {
				pn = r.JID
			}
			n := strings.NewReplacer("+", "", " ", "").Replace(r.Query)
			if _, ok := cands[n]; !ok {
				n = pn.User
			}
			if _, ok := cands[n]; !ok {
				continue
			}
			if r.IsIn && pn.Server == types.DefaultUserServer {
				cache.seen[n] = pn
			} else if !r.IsIn {
				cache.seen[n] = types.JID{}
			}
		}
		cache.mu.Unlock()
	}
	var out []phoneName
	cache.mu.Lock()
	for _, n := range nums {
		if pn := cache.seen[n]; !pn.IsEmpty() {
			out = append(out, phoneName{pn, cands[n]})
		}
	}
	cache.mu.Unlock()
	return out, err
}

func (s *Session) handleContacts(json.RawMessage) (any, error) {
	cli := s.client()
	if cli.Store.ID == nil {
		return nil, &Error{"unlinked", "link this device first"}
	}
	// sendTimeout: IsOnWhatsApp is a round trip on top of the store reads.
	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	all, err := cli.Store.Contacts.GetAllContacts(ctx)
	if err != nil {
		return nil, err
	}
	own := cli.Store.ID.User
	out, seen := []contact{}, map[string]bool{}
	for jid, ci := range all {
		jid = jid.ToNonAD()
		name := savedName(ci)
		if name == "" || (jid.Server != types.DefaultUserServer && jid.Server != types.HiddenUserServer) ||
			isUs(cli.Store.ID, jid) || isUs(&cli.Store.LID, jid) {
			continue
		}
		pn := jid
		if jid.Server == types.HiddenUserServer {
			pn, _ = cli.Store.LIDs.GetPNForLID(ctx, jid)
		}
		if pn.Server == types.DefaultUserServer {
			if n := phoneBook.name(pn.User, own); n != "" {
				name = n
			}
		}
		if key := contactKey(ctx, cli, jid); !seen[key] {
			seen[key] = true
			out = append(out, contact{JID: key, Name: name})
		}
	}
	phones, err := bookContacts(phoneBook.candidates(own), onWhatsApp, func(p []string) ([]types.IsOnWhatsAppResponse, error) {
		return cli.IsOnWhatsApp(ctx, p)
	})
	if err != nil {
		s.log.Warnf("contacts: the book's numbers: %v", err)
	}
	for _, p := range phones {
		if key := contactKey(ctx, cli, p.PN); !seen[key] && !isUs(cli.Store.ID, p.PN) && !isUs(&cli.Store.LID, p.PN) {
			seen[key] = true
			out = append(out, contact{JID: key, Name: p.Name})
		}
	}
	sortContacts(out)
	withPhotos(s.photos, out)
	return out, nil
}
