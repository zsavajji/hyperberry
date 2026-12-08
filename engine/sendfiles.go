package main

import (
	"encoding/json"
	"os"
	"path/filepath"
	"strings"
)

// A media send keeps a hard link (or copy) of its file in outbox-engine/ from the moment it is queued, so it doesn't depend on
// the original staying. extra.original is the file it stands for. The files go only in released and dropped.
type sendFiles struct{ dir string }

func (s *Session) files() sendFiles { return sendFiles{s.srv.dir} }

func outboxDir(dir string) string {
	d, _ := filepath.Abs(filepath.Join(dir, "outbox-engine"))
	return d
}

// posterPath: the row keeps no poster, so a rebuild after a restart reads it here.
func posterPath(dir, id string) string { return filepath.Join(outboxDir(dir), id+".poster") }

func uiOutboxDir(dir, id string) string {
	return filepath.Join(filepath.Dir(outboxDir(dir)), "outbox", id)
}

func withOriginal(extra, original string) string {
	b, err := json.Marshal(original)
	if err != nil {
		return extra
	}
	return withKey(extra, "original", string(b))
}

// keep: a poster that can't be written is a video that goes without one.
func (f sendFiles) keep(id, src string, poster []byte) (path string, err error) {
	path = filepath.Join(outboxDir(f.dir), id+filepath.Ext(src))
	if err = os.MkdirAll(filepath.Dir(path), 0o755); err != nil {
		return "", err
	}
	if os.Link(src, path) != nil { // another file system, or none that links
		if err = copyFile(src, path); err != nil {
			return "", err
		}
	}
	if len(poster) > 0 {
		writeFile(posterPath(f.dir, id), poster)
	}
	return path, nil
}

// released runs in the op that ends a send. Once sent, the row's path (and any forward's) goes back to the original if it is
// still there outside cache/, whose names are reused; else the kept file stays for the bubble. A failed send keeps both
// files: msg.retry needs them.
func (f sendFiles) released(t *storeTx, row msgRow, sent bool) {
	gone := []string{posterPath(f.dir, row.ID)}
	var x struct{ Original string }
	json.Unmarshal([]byte(row.Extra), &x) // "" or not ours: no original
	cache := filepath.Join(filepath.Dir(outboxDir(f.dir)), "cache") + string(filepath.Separator)
	if _, err := os.Stat(x.Original); sent && err == nil && x.Original != "" && !strings.HasPrefix(x.Original, cache) && filepath.Dir(row.Path) == outboxDir(f.dir) {
		t.exec("UPDATE messages SET path = ? WHERE path = ?", x.Original, row.Path)
		t.exec("UPDATE messages SET extra = NULLIF(json_remove(extra, '$.original'), '{}') WHERE chat = ? AND id = ? AND json_valid(extra)",
			row.Chat, row.ID)
		gone = append(gone, row.Path)
	}
	t.after = append(t.after, func() {
		for _, p := range gone {
			os.Remove(p)
		}
	})
}

// dropped removes, after the commit, only files in outbox-engine/ and outbox/<id>/, never a file elsewhere. What
// another row still points to (a forward) stays.
func (f sendFiles) dropped(t *storeTx, row msgRow) {
	if !row.Out {
		return
	}
	held := func(prefix string) bool {
		var n int
		return t.tx.QueryRow("SELECT 1 FROM messages WHERE instr(path, ?) = 1 LIMIT 1", prefix).Scan(&n) == nil
	}
	gone := []string{posterPath(f.dir, row.ID)}
	if row.Kind == msgVoice {
		gone = append(gone, oggPath(f.dir, row.ID))
	}
	if row.Path != "" && filepath.Dir(row.Path) == outboxDir(f.dir) && !held(row.Path) {
		gone = append(gone, row.Path)
	}
	ui := uiOutboxDir(f.dir, row.ID)
	if _, err := os.Stat(ui); err != nil || held(ui+string(filepath.Separator)) { // held scans the table: only for a directory that is there
		ui = ""
	}
	t.after = append(t.after, func() {
		for _, p := range gone {
			os.Remove(p)
		}
		if ui != "" {
			os.RemoveAll(ui)
		}
	})
}
