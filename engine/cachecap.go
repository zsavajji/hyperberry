package main

import (
	"io/fs"
	"os"
	"path/filepath"
	"sort"
	"strings"
	"time"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

// Limits for data/cache/, in MB: voice notes' decoded audio (5.5 MB a minute) and photo previews,
// all remade when needed. The limit is prefs.set's cacheMB.
const (
	cacheDefaultMB = 64
	cacheMaxMB     = 512
)

const uploadMaxAge = 24 * time.Hour

// pruneCache removes the oldest files first, never keep (the file just made). Files under
// cache/upload/ do not count toward limit: they go only after uploadMaxAge.
func pruneCache(dir string, limit int64, keep string, now time.Time, log waLog.Logger) {
	root := filepath.Join(dir, "cache")
	upload := filepath.Join(root, "upload") + string(filepath.Separator)
	type entry struct {
		path string
		size int64
		mod  time.Time
	}
	var files []entry
	var total int64
	remove := func(path string) bool {
		if err := os.Remove(path); err != nil && !os.IsNotExist(err) {
			log.Warnf("cache: %v", err)
			return false
		}
		return true
	}
	filepath.WalkDir(root, func(path string, d fs.DirEntry, err error) error {
		if err != nil || d.IsDir() {
			return nil
		}
		info, err := d.Info()
		if err != nil {
			return nil
		}
		if strings.HasPrefix(path, upload) {
			if now.Sub(info.ModTime()) > uploadMaxAge {
				remove(path)
			}
			return nil
		}
		total += info.Size()
		if path != keep {
			files = append(files, entry{path, info.Size(), info.ModTime()})
		}
		return nil
	})
	if total <= limit {
		return
	}
	sort.Slice(files, func(i, j int) bool { return files[i].mod.Before(files[j].mod) })
	for _, f := range files {
		if total <= limit {
			return
		}
		if remove(f.path) {
			total -= f.size
		}
	}
}
