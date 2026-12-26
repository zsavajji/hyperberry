package main

import (
	"context"
	"database/sql"
	"encoding/json"
	"sort"
	"strings"

	"github.com/polymorfa/hypermeow"
	"github.com/polymorfa/hypermeow/proto/waE2E"
	"github.com/polymorfa/hypermeow/types"
)

func displayName(ctx context.Context, cli *whatsmeow.Client, jid, alt types.JID) string {
	return resolveName(ctx, cli, jid, alt, "")
}

func resolveName(ctx context.Context, cli *whatsmeow.Client, jid, alt types.JID, push string) string {
	// WhatsApp's own account (its tips and notices) has no contact card, so it would be "+0".
	if j := jid.ToNonAD(); j == types.PSAJID || j == types.LegacyPSAJID {
		return "WhatsApp"
	}
	name, ids, infos := lookupName(ctx, cli, jid, alt)
	if name != "" {
		return name
	}
	if push != "" {
		return push
	}
	for _, j := range ids {
		if j.Server == types.DefaultUserServer {
			return "+" + j.User
		}
	}
	for _, ci := range infos {
		if ci.RedactedPhone != "" {
			return ci.RedactedPhone
		}
	}
	// Nothing known: "", which setName skips, so a name found earlier is never overwritten by a
	// placeholder.
	return ""
}

// bookPhoto is the path of the picture jid has in the phone's address book, "" for none.
func bookPhoto(ctx context.Context, cli *whatsmeow.Client, jid types.JID) string {
	jid = jid.ToNonAD()
	if jid.Server == types.HiddenUserServer {
		jid, _ = cli.Store.LIDs.GetPNForLID(ctx, jid)
	}
	if jid.Server != types.DefaultUserServer || cli.Store.ID == nil {
		return ""
	}
	return phoneBook.photo(jid.User, cli.Store.ID.User)
}

// "" for none, never a phone-number placeholder, so it cannot replace a push name.
func storedName(ctx context.Context, cli *whatsmeow.Client, jid, alt types.JID) string {
	name, _, _ := lookupName(ctx, cli, jid, alt)
	return name
}

func lookupName(ctx context.Context, cli *whatsmeow.Client, jid, alt types.JID) (name string, ids []types.JID, infos []types.ContactInfo) {
	for _, j := range []types.JID{jid.ToNonAD(), alt.ToNonAD()} {
		if j.IsEmpty() {
			continue
		}
		ids = append(ids, j)
		// ponytail: one counterpart lookup per address; hypermeow caches them.
		switch j.Server {
		case types.DefaultUserServer:
			if l, err := cli.Store.LIDs.GetLIDForPN(ctx, j); err == nil && !l.IsEmpty() {
				ids = append(ids, l)
			}
		case types.HiddenUserServer:
			if p, err := cli.Store.LIDs.GetPNForLID(ctx, j); err == nil && !p.IsEmpty() {
				ids = append(ids, p)
			}
		}
	}
	for _, j := range ids {
		if ci, err := cli.Store.Contacts.GetContact(ctx, j); err == nil {
			infos = append(infos, ci)
		}
	}
	own := ""
	if cli.Store.ID != nil { // nil while unlinked
		own = cli.Store.ID.User
	}
	for _, j := range ids {
		if j.Server == types.DefaultUserServer {
			if n := phoneBook.name(j.User, own); n != "" {
				return n, ids, infos
			}
		}
	}
	for _, pick := range []func(types.ContactInfo) string{
		func(c types.ContactInfo) string { return c.FullName },
		func(c types.ContactInfo) string { return c.FirstName },
		func(c types.ContactInfo) string { return c.BusinessName },
		func(c types.ContactInfo) string { return c.PushName },
	} {
		for _, ci := range infos {
			if n := pick(ci); n != "" {
				return n, ids, infos
			}
		}
	}
	return "", ids, infos
}

// Reads the current names first and writes only what differs: messages has no index on sender, so
// an UPDATE per person would scan the table per person.
// ponytail: two reads and a contact lookup per person on every connect; add an "only after a
// contacts sync" flag if it shows on a big account.
func (st *Store) renameAll(ctx context.Context, t *storeTx, cli *whatsmeow.Client) {
	chats := map[string]string{}
	senders := map[string][]string{} // group sender -> the names its messages carry
	read := func(q string, args []any, row func(k string, name sql.NullString)) {
		rows, err := t.tx.Query(q, args...)
		if err != nil {
			t.log.Warnf("rename all: %v", err)
			return
		}
		defer rows.Close() // closed before any write below
		for rows.Next() {
			var k string
			var n sql.NullString
			if rows.Scan(&k, &n) == nil {
				row(k, n)
			}
		}
	}
	read("SELECT jid, name FROM chats WHERE kind = ?", []any{chatUser}, func(k string, n sql.NullString) {
		chats[k] = n.String
	})
	read("SELECT DISTINCT sender, sender_name FROM messages WHERE sender IS NOT NULL AND sender != ''", nil,
		func(k string, n sql.NullString) { senders[k] = append(senders[k], n.String) })

	people := map[string]bool{}
	for k := range chats {
		people[k] = true
	}
	for k := range senders {
		people[k] = true
	}
	for k := range people {
		j, err := types.ParseJID(k)
		if err != nil || j.IsEmpty() {
			continue
		}
		name := storedName(ctx, cli, j, types.EmptyJID)
		if name == "" {
			continue
		}
		if cur, ok := chats[k]; ok && cur != name {
			t.setName(k, name)
		}
		for _, sn := range senders[k] {
			if sn != name { // a NULL reads as "", which differs
				t.renameSender(k, name)
				break
			}
		}
	}
}

func (t *storeTx) renameSender(key, name string) {
	t.exec("UPDATE messages SET sender_name = ?1 WHERE sender = ?2 AND sender_name IS NOT ?1", name, key)
}

// mention is a person an "@" in a message's text points at; JID is "" for ourselves.
type mention struct {
	JID  string `json:"jid"`
	Name string `json:"name"`
}

// WhatsApp sends "@<number>" for each mentioned person; it becomes "@name".
func mentionNames(ctx context.Context, t *storeTx, cli *whatsmeow.Client, ci *waE2E.ContextInfo, text string) (string, []mention) {
	var ms []mention
	byUser := map[string]string{}
	for _, s := range ci.GetMentionedJID() {
		j, err := types.ParseJID(s)
		if _, dup := byUser[j.User]; err != nil || j.IsEmpty() || dup || !strings.Contains(text, "@"+j.User) {
			continue
		}
		m := mention{}
		if isUs(cli.Store.ID, j) || isUs(&cli.Store.LID, j) {
			m.Name = cli.Store.PushName // no link: our own page is the profile's
		} else {
			m.JID = chatKey(ctx, t, cli.Store.LIDs, j, types.EmptyJID)
			m.Name = resolveName(ctx, cli, j, types.EmptyJID, "")
		}
		if m.Name == "" {
			m.Name = j.User
		}
		byUser[j.User] = m.Name
		ms = append(ms, m)
	}
	return atNames(text, byUser), ms
}

// The longest user goes first, so "@123" never eats the start of "@1234".
func atNames(text string, byUser map[string]string) string {
	users := make([]string, 0, len(byUser))
	for u := range byUser {
		users = append(users, u)
	}
	sort.Slice(users, func(i, j int) bool { return len(users[i]) > len(users[j]) })
	var pairs []string // a Replacer tries these in order, in one pass over text
	for _, u := range users {
		pairs = append(pairs, "@"+u, "@"+byUser[u])
	}
	return strings.NewReplacer(pairs...).Replace(text)
}

// Turns the bubble's "@Anna Lee" into WhatsApp's "@<number>", the user part of the person's JID.
// ponytail: sends the UI's chat-key JIDs (LID first), even in a group addressed by phone number;
// send the phone number there if Android shows such a mention wrong.
func mentionWire(text string, ms []mention) (wire string, jids []string) {
	sorted := append([]mention(nil), ms...) // longest name first, so "@Ann" never takes the start of "@Anna"
	sort.SliceStable(sorted, func(i, j int) bool { return len(sorted[i].Name) > len(sorted[j].Name) })
	var pairs []string
	seen := map[string]bool{}
	for _, m := range sorted {
		j, err := types.ParseJID(m.JID)
		if err != nil || j.IsEmpty() || m.Name == "" || !strings.Contains(text, "@"+m.Name) {
			continue
		}
		pairs = append(pairs, "@"+m.Name, "@"+j.User)
		if !seen[j.String()] {
			seen[j.String()] = true
			jids = append(jids, j.String())
		}
	}
	if len(pairs) == 0 {
		return text, nil
	}
	return strings.NewReplacer(pairs...).Replace(text), jids
}

func withMentions(extra string, ms []mention) string {
	x := map[string]json.RawMessage{}
	if extra != "" && json.Unmarshal([]byte(extra), &x) != nil {
		return extra
	}
	b, err := json.Marshal(ms)
	if err != nil {
		return extra
	}
	x["mentions"] = b
	if b, err = json.Marshal(x); err != nil {
		return extra
	}
	return string(b)
}
