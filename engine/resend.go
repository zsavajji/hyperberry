package main

import (
	"context"
	"encoding/json"
)

// handleResend asks our main phone to send a message again; the answer arrives as an ordinary message
// event that replaces the row.
func (s *Session) handleResend(req json.RawMessage) (any, error) {
	var r struct{ Chat, ID string }
	if err := json.Unmarshal(req, &r); err != nil || r.Chat == "" || r.ID == "" {
		return nil, &Error{"bad_request", "msg.resend needs chat and id"}
	}
	cli, jid, err := s.linked(r.Chat)
	if err != nil {
		return nil, err
	}
	row, err := s.store.reactable(r.Chat, r.ID)
	if err != nil {
		return nil, err
	}
	sender, err := reactSender(row, jid)
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(context.Background(), sendTimeout)
	defer cancel()
	_, err = cli.SendPeerMessage(ctx, cli.BuildUnavailableMessageRequest(jid, sender, r.ID))
	return nil, err
}
