package main

import (
	"context"
	"encoding/json"
	"errors"
	"io/fs"
	"os"
	"path/filepath"
	"slices"
	"strings"
	"time"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/types"
)

// bookCheckEvery: someone who joins WhatsApp gets the rows on their contact page within a day.
const bookCheckEvery = 24 * time.Hour

// Our rows on a contact's page in the phone's Contacts, through the root addon contact-rows (../contacts-patch). Without it the folders
// aren't there, and nothing is written.
const (
	rowsObject = "/pps/services/contactrows/com.zsavajji.hyperberry"
	// The saved numbers known not to be on WhatsApp: a number that isn't in it keeps its rows. The folder gives it Contacts' group.
	rowsFile = "/var/contact-rows/numbers/com.zsavajji.hyperberry"
)

type contactRow struct {
	Title  string `json:"title"`
	Under  string `json:"under"`
	Icon   string `json:"icon"`
	Target string `json:"target"`
	Data   string `json:"data"`
	Hide   string `json:"hide"`
}

// contactRows is the object's text. app is our folder's name under /apps.
func contactRows(app string) []byte {
	row := func(title, under, extra string) contactRow {
		return contactRow{title, under, "/apps/" + app + "/public/native/icon-90.png", "com.zsavajji.hyperberry.contact", "TEL:%n" + extra, filepath.Base(rowsFile)}
	}
	raw, _ := json.Marshal([]contactRow{
		row("HyperBerry voice call", "call", "\nX-HYPERBERRY-CALL:audio"),
		row("HyperBerry video call", "call", "\nX-HYPERBERRY-CALL:video"),
		row("HyperBerry chat", "message", ""),
	})
	return []byte("rows:json:" + string(raw) + "\n")
}

type waCacheFile struct {
	Checked time.Time
	Seen    map[string]string // the account's number, "" for not on WhatsApp
}

func (c *waCache) load(path string) {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.path = path
	var f waCacheFile
	if raw, err := os.ReadFile(path); err != nil || json.Unmarshal(raw, &f) != nil {
		return
	}
	c.checked = f.Checked
	for n, user := range f.Seen {
		c.seen[n] = types.JID{}
		if user != "" {
			c.seen[n] = types.NewJID(user, types.DefaultUserServer)
		}
	}
}

func (c *waCache) save() {
	c.mu.Lock()
	defer c.mu.Unlock()
	f := waCacheFile{c.checked, make(map[string]string, len(c.seen))}
	for n, pn := range c.seen {
		f.Seen[n] = pn.User
	}
	writeBook(c.path, f)
}

func (c *waCache) stale(now time.Time) bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	return now.Sub(c.checked) >= bookCheckEvery || c.checked.After(now)
}

func (c *waCache) replace(seen map[string]types.JID, now time.Time) {
	c.mu.Lock()
	defer c.mu.Unlock()
	c.seen, c.checked = seen, now
}

// absent is false too for a number never asked about.
func (c *waCache) absent(n string) bool {
	c.mu.Lock()
	defer c.mu.Unlock()
	pn, ok := c.seen[n]
	return ok && pn.IsEmpty()
}

// checkBook asks about the whole address book once a day, and about its new numbers when it changed; then it writes the rows' file.
// ponytail: only on connecting and on a changed book. A connection that lasts for days puts the daily check off until it drops.
func (s *Session) checkBook(cli *whatsmeow.Client, changed bool) {
	onWhatsApp.check.Lock()
	defer onWhatsApp.check.Unlock()
	if cli.Store.ID == nil {
		return
	}
	own, now := cli.Store.ID.User, time.Now()
	if stale := onWhatsApp.stale(now); stale || changed {
		cache := onWhatsApp
		if stale {
			cache = &waCache{seen: map[string]types.JID{}}
		}
		ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
		defer cancel()
		found, err := bookContacts(phoneBook.candidates(own), cache, func(p []string) ([]types.IsOnWhatsAppResponse, error) {
			return cli.IsOnWhatsApp(ctx, p)
		})
		if err != nil {
			s.log.Warnf("contact book: who is on WhatsApp: %v", err)
		} else {
			s.log.Infof("contact book: %d numbers on WhatsApp", len(found))
			if stale {
				onWhatsApp.replace(cache.seen, now)
			}
		}
		onWhatsApp.save()
	}
	app := filepath.Base(filepath.Dir(filepath.Dir(onWhatsApp.path))) // <app>/data/whatsapp.json
	// The numbers first: the rows are shown for all of them while there is no list.
	numbers := " " + strings.Join(phoneBook.absent(own, onWhatsApp.absent), " ") + " "
	err := writeIfFolder(rowsFile, []byte(numbers), 0o640)
	if err == nil {
		err = writeIfFolder(rowsObject, contactRows(app), 0o644)
	}
	if err != nil {
		s.log.Warnf("contact book: the contact page's rows: %v", err)
	}
}

// absent is the saved numbers none of whose full forms is on WhatsApp, as the rows look them up: "+" and all the digits for one saved with
// + or 00, else its digits. The book has lost the +, so both are there; a short foreign number was asked about as one of ours, and only
// its digits are, without the +.
func (b *addressBook) absent(own string, gone func(string) bool) (out []string) {
	cc := callingCode(own)
	b.mu.RLock()
	defer b.mu.RUnlock()
	for d := range b.byNumber {
		forms := fullForms(d, cc)
		all := len(forms) > 0
		for _, n := range forms {
			if gone(n) {
				out = append(out, "+"+n)
			} else {
				all = false
			}
		}
		if all {
			out = append(out, d)
		}
	}
	slices.Sort(out)
	return slices.Compact(out)
}

// writeIfFolder does nothing when the folder isn't there.
func writeIfFolder(path string, data []byte, mode os.FileMode) error {
	if err := os.WriteFile(path, data, mode); !errors.Is(err, fs.ErrNotExist) {
		return err
	}
	return nil
}
