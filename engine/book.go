package main

import (
	"encoding/json"
	"maps"
	"os"
	"sort"
	"strings"
	"sync"
)

// phoneBook is the phone's address book, which only the UI can read. Kept on disk because the
// engine restarts headless.
var phoneBook = &addressBook{}

type addressBook struct {
	mu       sync.RWMutex
	path     string
	byNumber map[string]string
	photos   map[string]string // the contact's small picture on the phone; only the UI can read the file
}

type bookEntry struct{ Number, Name string }

// bookDigits is the digits of a number without the international prefix ("00"); a national
// number keeps its leading zero.
func bookDigits(s string) string {
	d := strings.Map(func(r rune) rune {
		if r >= '0' && r <= '9' {
			return r
		}
		return -1
	}, s)
	return strings.TrimPrefix(d, "00")
}

// twoDigitCodes are E.164's two-digit country codes; 1 and 7 have one digit, the rest three.
const twoDigitCodes = " 20 27 30 31 32 33 34 36 39 40 41 43 44 45 46 47 48 49 51 52 53 54 55 56 57 58 60 61 62 63 64 65 66 81 82 84 86 90 91 92 93 94 95 98 "

func callingCode(number string) string {
	n := 3
	switch {
	case strings.HasPrefix(number, "1"), strings.HasPrefix(number, "7"):
		n = 1
	case len(number) >= 2 && strings.Contains(twoDigitCodes, " "+number[:2]+" "):
		n = 2
	}
	if len(number) < n {
		return ""
	}
	return number[:n]
}

// name matches a number saved without a country code only inside our own country (own is our number).
// ponytail: the country is the linked account's, not the SIM's; a book kept in two countries misses
// one of them. Send the SIM's country from the UI if that shows.
func (b *addressBook) name(user, own string) string {
	b.mu.RLock()
	defer b.mu.RUnlock()
	return bookFind(b.byNumber, user, own)
}

// photo is the path of the person's picture in the address book, "" for none.
func (b *addressBook) photo(user, own string) string {
	b.mu.RLock()
	defer b.mu.RUnlock()
	return bookFind(b.photos, user, own)
}

func bookFind(m map[string]string, user, own string) string {
	if n := m[user]; n != "" {
		return n
	}
	cc := callingCode(own)
	if cc == "" || !strings.HasPrefix(user, cc) {
		return ""
	}
	tail := user[len(cc):]
	if n := m[tail]; n != "" {
		return n
	}
	return m["0"+tail]
}

func (b *addressBook) load(path string) {
	b.mu.Lock()
	defer b.mu.Unlock()
	b.path, b.byNumber, b.photos = path, readBook(path), readBook(path+photosSuffix)
}

// photosSuffix: the pictures' paths are in a file of their own beside the names, book.json.photos.
const photosSuffix = ".photos"

func readBook(path string) (m map[string]string) {
	if raw, err := os.ReadFile(path); err != nil || json.Unmarshal(raw, &m) != nil {
		return nil
	}
	return m
}

// writeBook ignores a failed write: the book stays in memory. There is no log here.
func writeBook(path string, m any) {
	if raw, err := json.Marshal(m); err == nil {
		tmp := path + ".tmp"
		if os.WriteFile(tmp, raw, 0o600) == nil && os.Rename(tmp, path) != nil {
			os.Remove(tmp)
		}
	}
}

// setPhotos takes number -> picture path as the UI sent them; it reports whether anything changed.
func (b *addressBook) setPhotos(photos map[string]string) (changed bool) {
	m := map[string]string{}
	for number, path := range photos {
		if d := bookDigits(number); len(d) >= 6 && path != "" {
			m[d] = path
		}
	}
	b.mu.Lock()
	defer b.mu.Unlock()
	if maps.Equal(m, b.photos) {
		return false
	}
	b.photos = m
	if b.path != "" {
		writeBook(b.path+photosSuffix, m)
	}
	return true
}

// set reports whether anything changed: the UI sends the book on every connect. Numbers under 6
// digits are short codes and skipped; of two contacts sharing a number the first counts.
func (b *addressBook) set(entries []bookEntry) (changed bool) {
	m := make(map[string]string, len(entries))
	for _, e := range entries {
		d, name := bookDigits(e.Number), strings.TrimSpace(e.Name)
		if name == "" || len(d) < 6 || m[d] != "" {
			continue
		}
		m[d] = name
	}
	b.mu.Lock() // held through the write, so two sets can't land on disk out of order
	defer b.mu.Unlock()
	if maps.Equal(m, b.byNumber) {
		return false
	}
	b.byNumber = m
	if b.path != "" {
		writeBook(b.path, m)
	}
	return true
}

// fullForms is every full number a saved one may be. Whether it was typed with its country code is a guess: a leading 0
// is national (tried with and without it); 11 digits or more is international; shorter is national. Not every form is
// tried, so a wrong guess does not land on someone else's number.
func fullForms(d, cc string) []string {
	switch {
	case strings.HasPrefix(d, "0"):
		if cc != "" {
			return []string{cc + d[1:], cc + d}
		}
	case len(d) >= 11:
		return []string{d}
	case cc != "":
		return []string{cc + d}
	}
	return nil
}

// candidates is every full number the book's entries may be, each with its name.
// ponytail: the country is the linked account's, as in name().
func (b *addressBook) candidates(own string) map[string]string {
	cc := callingCode(own)
	b.mu.RLock()
	defer b.mu.RUnlock()
	keys := make([]string, 0, len(b.byNumber))
	for d := range b.byNumber {
		keys = append(keys, d)
	}
	sort.Strings(keys)
	out := map[string]string{}
	for _, d := range keys {
		for _, num := range fullForms(d, cc) {
			if _, ok := out[num]; !ok && num != own {
				out[num] = b.byNumber[d]
			}
		}
	}
	return out
}
