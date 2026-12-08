package main

import (
	"encoding/json"
	"time"
)

func (s *Sim) handleContactBlock(req json.RawMessage) (any, error) {
	chat, block, err := parseBlock(req)
	if err != nil {
		return nil, err
	}
	jid, err := s.chat(chat)
	if err != nil {
		return nil, err
	}
	if !isPerson(jid) {
		return nil, &Error{"bad_chat", "not a person: " + chat}
	}
	time.Sleep(simDelay)
	s.mu.Lock()
	defer s.mu.Unlock()
	if s.blocked == nil {
		s.blocked = map[string]bool{}
	}
	s.blocked[chat] = block
	return nil, nil
}

func (s *Sim) handleStar(req json.RawMessage) (any, error) {
	r, err := parseStar(req)
	if err != nil {
		return nil, err
	}
	if _, err := s.chat(r.Chat); err != nil {
		return nil, err
	}
	time.Sleep(simDelay)
	_, err = s.store.applyStar(r)
	return nil, err
}

func (s *Sim) handleChatClear(req json.RawMessage) (any, error) {
	return s.clearChat(req, "chat.clear", false)
}

func (s *Sim) handleChatDelete(req json.RawMessage) (any, error) {
	return s.clearChat(req, "chat.delete", true)
}

func (s *Sim) clearChat(req json.RawMessage, cmd string, drop bool) (any, error) {
	chat, err := parseChatReq(req, cmd)
	if err != nil {
		return nil, err
	}
	if _, err := s.chat(chat); err != nil {
		return nil, err
	}
	time.Sleep(simDelay)
	s.store.applyClear(chat, drop)
	return nil, nil
}
