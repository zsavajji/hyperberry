// hyperberryd is HyperBerry's WhatsApp engine. It serves the UI over loopback TCP.

// Names go through libsocket's getaddrinfo: on mobile data _CS_RESOLVE, all Go's resolver reads,
// holds a placeholder 0.0.0.0; BB10 keeps the real servers in /pps/services/networking/interfaces.
//
//go:debug netdns=cgo
package main

import (
	"context"
	"flag"
	"fmt"
	"io"
	"os"
	"path/filepath"
	rdebug "runtime/debug"

	_ "github.com/mattn/go-sqlite3"
	"github.com/polymorfa/hypermeow/proto/waCompanionReg"
	"github.com/polymorfa/hypermeow/store"
	"github.com/polymorfa/hypermeow/store/sqlstore"
	waLog "github.com/polymorfa/hypermeow/util/log"
	"google.golang.org/protobuf/proto"
)

func main() {
	// The headless service gets no arguments; BB10 sets HOME to the app's data/, which the UI reads too.
	home := os.Getenv("HOME")
	if home == "" {
		home = "."
	}
	data := flag.String("data", home, "data directory: session.db, chats.db, engine.json, logs/")
	logTo := flag.String("log", "", `log file (default <data>/logs/hyperberryd.log; "-" for stderr)`)
	debug := flag.Bool("debug", false, "log the protocol (as does a file <data>/debug)")
	osName := flag.String("os", "Windows", "OS name the phone shows for this device (fixed at linking)")
	days := flag.Uint("days", 90, "ask the phone for this many days of history at linking (0: all)")
	sim := flag.Bool("sim", false, "serve the simulated account of step 1.12 (as does a file <data>/sim)")
	flag.Parse()

	level := "INFO"
	// The phone starts the engine with no arguments, so a marker file turns debug on there.
	if _, err := os.Stat(filepath.Join(*data, "debug")); *debug || err == nil {
		level = "DEBUG"
	}
	var log waLog.Logger
	if *logTo == "-" {
		log = newLogger(os.Stderr, level)
	} else {
		path := *logTo
		if path == "" {
			path = filepath.Join(*data, "logs", "hyperberryd.log")
		}
		w, err := openRotator(path, logMax)
		if err != nil {
			fatal("log:", err)
		}
		fatalOut = w
		log = newLogger(w, level)
		// A panic or fatal error goes to stderr, which nothing reads on the phone: crash.log keeps a
		// copy. A kill from outside leaves nothing.
		if f, err := os.OpenFile(filepath.Join(filepath.Dir(path), "crash.log"),
			os.O_APPEND|os.O_CREATE|os.O_WRONLY, 0o600); err == nil {
			if err := rdebug.SetCrashOutput(f, rdebug.CrashOptions{}); err != nil {
				log.Warnf("crash output: %v", err)
			}
		}
	}

	// The phone caps RLIMIT_DATA at 30 MiB, 128 MiB with the headless-mem addon. Set after the log
	// opens so the rlimit line is logged.
	// ponytail: the live heap is unmeasured; raise the fraction if the collector runs too often.
	memMB = readMemMB(log)
	rdebug.SetMemoryLimit(goMemLimit(memMB))
	log.Infof("engine memory at start: %s", memUsage())

	identity(*osName, *days)
	ctx := context.Background()
	// WAL: in the rollback journal a read held over 5 s on one hypermeow connection failed another's
	// write. Immediate transactions: WAL fails a read-then-write one at once if a write landed between.
	db := "file:" + filepath.Join(*data, "session.db") + "?_foreign_keys=on&_journal_mode=WAL&_busy_timeout=5000&_txlock=immediate"
	container, err := sqlstore.New(ctx, "sqlite3", db, log.Sub("db"))
	if err != nil {
		fatal("open store:", err)
	}
	if _, err := os.Stat(filepath.Join(*data, "sim")); err == nil {
		*sim = true
	}
	runEngine(container, *data, log, *sim)
}

// identity is fixed at linking. A web identity gets only the latest few chats; Windows as Desktop
// with full sync gets the whole history; macOS as Desktop is refused. The version is Windows 11 23H2's.
func identity(osName string, days uint) {
	store.SetOSInfo(osName, [3]uint32{10, 0, 22631})
	store.DeviceProps.PlatformType = waCompanionReg.DeviceProps_DESKTOP.Enum()
	store.DeviceProps.RequireFullSync = proto.Bool(true)
	if days > 0 {
		store.DeviceProps.HistorySyncConfig.FullSyncDaysLimit = proto.Uint32(uint32(days))
	}
}

// fatalOut is stderr, which nothing reads on the phone, until main has the log.
var fatalOut io.Writer = os.Stderr

func fatal(v ...any) {
	fmt.Fprintln(fatalOut, v...)
	os.Exit(1)
}
