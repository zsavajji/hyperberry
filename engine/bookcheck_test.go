package main

import (
	"encoding/json"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"github.com/polymorfa/hypermeow/types"
)

func TestAbsentRows(t *testing.T) {
	seen := map[string]types.JID{
		"393331111111": types.NewJID("393331111111", types.DefaultUserServer),
		"393332222222": {}, "39421234567": {}, "390421234567": {}, "39499999999": {}, "394512345678": {},
		"390499999999": types.NewJID("390499999999", types.DefaultUserServer),
	}
	c := &waCache{seen: seen}
	b := &addressBook{byNumber: map[string]string{
		"3331111111": "on it", "3332222222": "not", "393332222222": "the same, in full", "0421234567": "a landline",
		"0499999999": "a landline on it", "3334444444": "never asked", "4512345678": "+45 12345678, asked about as +39 45...",
	}}
	want := "+390421234567 +393332222222 +39421234567 +394512345678 +39499999999 0421234567 3332222222 393332222222 4512345678"
	if got := strings.Join(b.absent("393330000000", c.absent), " "); got != want {
		t.Errorf("got  %q\nwant %q", got, want)
	}
}

func TestContactRows(t *testing.T) {
	if err := writeIfFolder(filepath.Join(t.TempDir(), "no addon", "x"), nil, 0o640); err != nil {
		t.Error(err)
	}
	text := string(contactRows("com.app.test"))
	line, ok := strings.CutPrefix(text, "rows:json:")
	var rows []contactRow
	if err := json.Unmarshal([]byte(line), &rows); err != nil || !ok || strings.Count(text, "\n") != 1 || len(rows) != 3 {
		t.Fatalf("%q: %v", text, err) // a PPS attribute is one line
	}
	if rows[1].Data != "TEL:%n\nX-HYPERBERRY-CALL:video" || rows[2].Under != "message" {
		t.Errorf("%+v", rows)
	}
}

func TestWaCacheOnDisk(t *testing.T) {
	path, now := filepath.Join(t.TempDir(), "whatsapp.json"), time.Now()
	c := newCache()
	c.load(path)
	if !c.stale(now) {
		t.Error("never checked, yet not stale")
	}
	c.replace(map[string]types.JID{"391": types.NewJID("391", types.DefaultUserServer), "392": {}}, now)
	c.save()
	d := newCache()
	d.load(path)
	if d.stale(now.Add(time.Hour)) || !d.stale(now.Add(25*time.Hour)) || d.seen["391"].User != "391" || !d.absent("392") || d.absent("391") || d.absent("393") {
		t.Errorf("read back %+v, checked %v", d.seen, d.checked)
	}
}
