package main

// netWatch counts a link back after a drop as a change, so a call's media reconnects at once
// instead of waiting on meowcaller's 6 s silence watchdog.
type netWatch struct{ last string }

func (w *netWatch) moved(key string) bool {
	changed := key != "" && key != w.last
	w.last = key
	return changed
}
