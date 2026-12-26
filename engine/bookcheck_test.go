package main

import (
	"os"
	"path/filepath"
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
	path := filepath.Join(t.TempDir(), "rows")
	if err := writeRows(path, b.absent("393330000000", c.absent)); err != nil {
		t.Fatal(err)
	}
	if _, err := os.Stat(path); err == nil {
		t.Fatal("made the file without the patch")
	}
	os.WriteFile(path, []byte("something longer than what is written over it, to see that nothing of it stays behind; and then some more of it, and more"), 0o640)
	if err := writeRows(path, b.absent("393330000000", c.absent)); err != nil {
		t.Fatal(err)
	}
	want := " +390421234567 +393332222222 +39421234567 +394512345678 +39499999999 0421234567 3332222222 393332222222 4512345678 "
	if got, _ := os.ReadFile(path); string(got) != want {
		t.Errorf("got  %q\nwant %q", got, want)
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
