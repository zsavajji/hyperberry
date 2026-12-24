package main

import (
	"errors"
	"fmt"
	"strings"
	"sync"
	"testing"
	"time"

	waLog "github.com/polymorfa/hypermeow/util/log"
)

// hubCall: op is open, account+, account-, add, update or remove (item has just the id).
type hubCall struct {
	op   string
	item hubItem
}

type fakeHub struct {
	mu    sync.Mutex
	calls []hubCall
	fresh bool
	deny  string // the item op, add or update, that the Hub refuses
	dead  int    // the next calls that fail with ENXIO
}

func (h *fakeHub) rec(op string, it hubItem) error {
	h.mu.Lock()
	defer h.mu.Unlock()
	h.calls = append(h.calls, hubCall{op, it})
	if h.dead > 0 && op != "open" {
		h.dead--
		return udsError(6)
	}
	if op == h.deny {
		return errors.New("refused")
	}
	return nil
}

func (h *fakeHub) set(fresh bool, deny string) {
	h.mu.Lock()
	h.fresh, h.deny = fresh, deny
	h.mu.Unlock()
}

// install: call it before the notifier is made.
func (h *fakeHub) install(t *testing.T) {
	open, account, item, remove := hubOpenFn, hubAccountFn, hubItemFn, hubRemoveFn
	hubOpenFn = func(string) (bool, error) {
		h.rec("open", hubItem{})
		h.mu.Lock()
		defer h.mu.Unlock()
		return h.fresh, nil
	}
	hubAccountFn = func(add bool) error {
		if add {
			return h.rec("account+", hubItem{})
		}
		return h.rec("account-", hubItem{})
	}
	hubItemFn = func(it hubItem, add bool) error {
		if add {
			return h.rec("add", it)
		}
		return h.rec("update", it)
	}
	hubRemoveFn = func(id string) error { return h.rec("remove", hubItem{id: id}) }
	t.Cleanup(func() { hubOpenFn, hubAccountFn, hubItemFn, hubRemoveFn = open, account, item, remove }) // after the store's own
}

func (h *fakeHub) take() []hubCall {
	h.mu.Lock()
	defer h.mu.Unlock()
	c := h.calls
	h.calls = nil
	return c
}

func (h *fakeHub) wait(t *testing.T, n int) {
	t.Helper()
	for end := time.Now().Add(2 * time.Second); time.Now().Before(end); time.Sleep(10 * time.Millisecond) {
		h.mu.Lock()
		got := len(h.calls)
		h.mu.Unlock()
		if got >= n {
			return
		}
	}
	t.Fatalf("fewer than %d calls: %v", n, h.take())
}

func ops(c []hubCall) string {
	s := make([]string, len(c))
	for i, x := range c {
		s[i] = x.op
	}
	return strings.Join(s, " ")
}

func only(t *testing.T, c []hubCall, op string) hubItem {
	t.Helper()
	if len(c) != 1 || c[0].op != op {
		t.Fatalf("calls %q %v; want one %s", ops(c), c, op)
	}
	return c[0].item
}

func flush(t *testing.T, st *Store) {
	t.Helper()
	done := make(chan struct{})
	st.afterCommit(func() { st.nt.queue(func() { close(done) }, "the test") })
	select {
	case <-done:
	case <-time.After(2 * time.Second):
		t.Fatal("the notifier didn't catch up")
	}
}

func hubSim(t *testing.T) (*Sim, *Store, *conn, *fakeHub) {
	h := &fakeHub{}
	h.install(t)
	s, st, c := linkedSim(t)
	h.wait(t, 3)
	flush(t, st)
	if got := ops(h.take()); got != "open account- account+" {
		t.Fatalf("after the link: %s", got)
	}
	return s, st, c, h
}

func msg(s *Sim, n int, text string) {
	s.handleMsg([]byte(fmt.Sprintf(`{"n":%d,"text":%q}`, n, text)))
}

func item(t *testing.T, got hubItem, n int, body string, unread int, alert bool) {
	t.Helper()
	if age := time.Now().UnixMilli() - got.ts; age < 0 || age > 60000 {
		t.Errorf("ts %d is not now", got.ts)
	}
	got.ts = 0
	if want := (hubItem{hubItemID(simChats[n].jid), simChats[n].name, body, unread, 0, alert}); got != want {
		t.Errorf("item %+v; want %+v", got, want)
	}
}

func notifier(h *fakeHub, dir string, f func(*Notifier)) []hubCall {
	n := newNotifier(dir, waLog.Noop)
	f(n)
	n.close()
	return h.take()
}

func (h *fakeHub) kill(fresh bool) {
	h.mu.Lock()
	h.dead, h.fresh = 1, fresh
	h.mu.Unlock()
}

func runHub(st *Store, invs ...invocation) {
	in := make(chan invocation, len(invs))
	for _, i := range invs {
		in <- i
	}
	close(in)
	hubActions(st.srv, in, st.nt.removeItem, st.nt.hubDeletesChat, st.unreadBefore, st.nt.callAction, waLog.Noop)
}
