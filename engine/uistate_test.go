package main

import "testing"

func TestUIStatePerUI(t *testing.T) {
	var u uiState
	u.set("", false, "")
	u.set("card", true, "X")
	if !u.seen("X") || !u.shown() || u.openChat() != "X" {
		t.Fatal("card fullscreen on X")
	}
	u.set("", false, "") // the app reconnecting
	if !u.seen("X") || !u.shown() {
		t.Fatal("app state cleared the card's")
	}
	u.set("card", false, "")
	if u.seen("X") || u.shown() || u.openChat() != "" {
		t.Fatal("card minimised")
	}
	u.set("", true, "Y")
	if !u.seen("Y") || u.seen("X") || u.openChat() != "Y" {
		t.Fatal("app fullscreen on Y")
	}
}
