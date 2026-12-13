package chat

import (
	"bytes"
	"encoding/json"
	"testing"
)

func TestKeyChangeRefused(t *testing.T) {
	var sent []Msg
	c, err := New(bytes.Repeat([]byte{1}, 32), func(b []byte) {
		var m Msg
		json.Unmarshal(b, &m)
		sent = append(sent, m)
	})
	if err != nil {
		t.Fatal(err)
	}
	feed := func(m Msg) { b, _ := json.Marshal(m); c.Handle(b) }
	other, _ := New(bytes.Repeat([]byte{2}, 32), nil)
	evil, _ := New(bytes.Repeat([]byte{3}, 32), nil)

	var blob []byte
	c.Save = func(b []byte) { blob = b }
	feed(Msg{T: "welcome", Name: "alice"})
	feed(Msg{T: "users", Users: []UserInfo{{Name: "bob", Pub: other.priv.PublicKey().Bytes()}}})
	if err := c.SendText(ChatID{Name: "bob"}, "hi"); err != nil {
		t.Fatal(err)
	}
	feed(Msg{T: "users", Users: []UserInfo{{Name: "bob", Pub: evil.priv.PublicKey().Bytes()}}})
	if !c.Users["bob"].KeyChanged {
		t.Fatal("key change not noticed")
	}
	if err := c.SendText(ChatID{Name: "bob"}, "again"); err == nil {
		t.Fatal("sent to a changed key")
	}
	ch := c.Chats[ChatID{Name: "bob"}]
	if last := ch.Messages[len(ch.Messages)-1]; !last.Warning {
		t.Fatal("no visible warning")
	}
	note := c.Chats[ChatID{Name: "bob"}].Messages[0]
	if !note.Failed || len(c.outbox) != 0 {
		t.Fatal("waiting message for the old key kept")
	}
	c.AcceptKey("bob")
	n := len(sent)
	c.Retry(note)
	if len(sent) != n+1 || note.Failed || note.Pending != 1 {
		t.Fatal("retry after accepting")
	}

	// What was accepted and verified comes back in the next run.
	c.Verify("bob")
	next, _ := New(bytes.Repeat([]byte{1}, 32), func([]byte) {})
	if err := next.Load(blob); err != nil {
		t.Fatal(err)
	}
	next.Handle(mustJSON(Msg{T: "users", Users: []UserInfo{{Name: "bob", Pub: evil.priv.PublicKey().Bytes()}}}))
	if u := next.Users["bob"]; u.KeyChanged || !u.Verified {
		t.Fatalf("pin lost: %+v", u)
	}
	if err := next.Load([]byte("junk")); err == nil || next.StoreWarning == "" {
		t.Fatal("damaged blob not reported")
	}
}

func mustJSON(m Msg) []byte {
	b, _ := json.Marshal(m)
	return b
}
