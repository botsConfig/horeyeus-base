package mesh

import (
	"encoding/json"
	"fmt"
	"sync"
	"testing"

	"horeyeus/udpchat/internal/chat"
)

// app is a chat.Client (what the apps run) attached to a facade.
type app struct {
	mu      sync.Mutex
	c       *chat.Client
	f       *Facade
	signals []string
}

func attach(t *testing.T, n *Node, s []byte) *app {
	a := &app{f: NewFacade(n, t.TempDir())}
	var err error
	a.c, err = chat.New(s, func(b []byte) { go a.f.FromApp(b) })
	if err != nil {
		t.Fatal(err)
	}
	a.c.OnSignal = func(from string, box []byte) { a.signals = append(a.signals, from+":"+string(box)) }
	a.f.Attach(func(b []byte) {
		a.mu.Lock()
		defer a.mu.Unlock()
		var m chat.Msg
		json.Unmarshal(b, &m)
		a.c.Handle(b)
	}, nil)
	a.mu.Lock()
	a.c.Connect()
	a.mu.Unlock()
	return a
}

func (a *app) check(f func(c *chat.Client) bool) func() bool {
	return func() bool { a.mu.Lock(); defer a.mu.Unlock(); return f(a.c) }
}

func TestFacadeChat(t *testing.T) {
	hub, _ := start(t, 40, nil, nil)
	boot := []string{fmt.Sprintf("127.0.0.1:%d", hub.Port())}
	na, _ := start(t, 41, boot, func(c *Config) { c.Name = "Alice" })
	nb, _ := start(t, 42, boot, func(c *Config) { c.Name = "Bob" })
	alice, bob := attach(t, na, seed(41)), attach(t, nb, seed(42))
	wait(t, "both logged in", func() bool {
		return alice.check(func(c *chat.Client) bool { return c.Ready })() && bob.check(func(c *chat.Client) bool { return c.Ready })()
	})
	if !alice.check(func(c *chat.Client) bool { return c.CanCall() && c.Name == Short(na.ID.ID) })() {
		t.Fatal("welcome without mesh name or call capability")
	}

	// Alice adds Bob from his link; Bob learns Alice when her first message arrives.
	alice.mu.Lock()
	alice.f.FromApp(mustJSON(chat.Msg{T: "contact", Name: nb.Link()}))
	alice.mu.Unlock()
	bobName := Short(nb.ID.ID)
	wait(t, "alice knows bob", alice.check(func(c *chat.Client) bool { return c.Users[bobName] != nil }))
	alice.mu.Lock()
	err := alice.c.SendText(chat.ChatID{Name: bobName}, "hi bob, no servers")
	alice.mu.Unlock()
	if err != nil {
		t.Fatal(err)
	}
	aliceName := Short(na.ID.ID)
	wait(t, "bob reads it", bob.check(func(c *chat.Client) bool {
		ch := c.Chats[chat.ChatID{Name: aliceName}]
		return ch != nil && len(ch.Messages) > 0 && ch.Messages[len(ch.Messages)-1].Text == "hi bob, no servers"
	}))
	wait(t, "alice got the ack", alice.check(func(c *chat.Client) bool {
		return c.Chats[chat.ChatID{Name: bobName}].Messages[0].Pending == 0
	}))

	// A room: alice joins, writes; bob gets the room and the message.
	alice.mu.Lock()
	alice.c.Join("crew")
	alice.mu.Unlock()
	wait(t, "alice in crew", alice.check(func(c *chat.Client) bool { return len(c.Rooms["crew"]) == 1 }))
	alice.f.FromApp(mustJSON(chat.Msg{T: "invite", Room: "crew", To: bobName}))
	wait(t, "bob was told about crew", bob.check(func(c *chat.Client) bool { return len(c.Rooms["crew"]) == 2 }))
	wait(t, "alice sees bob in crew", alice.check(func(c *chat.Client) bool { return len(c.Rooms["crew"]) == 2 }))
	alice.mu.Lock()
	err = alice.c.SendText(chat.ChatID{Room: true, Name: "crew"}, "room hello")
	alice.mu.Unlock()
	if err != nil {
		t.Fatal(err)
	}
	wait(t, "bob reads the room", bob.check(func(c *chat.Client) bool {
		ch := c.Chats[chat.ChatID{Room: true, Name: "crew"}]
		return ch != nil && len(ch.Messages) > 0 && ch.Messages[len(ch.Messages)-1].Text == "room hello"
	}))

	// Call signals go through live.
	bob.mu.Lock()
	bob.c.SendSignal(aliceName, []byte("sealed-invite"))
	bob.mu.Unlock()
	wait(t, "alice gets the signal", alice.check(func(*chat.Client) bool { return len(alice.signals) == 1 }))
}

func mustJSON(v any) []byte { b, _ := json.Marshal(v); return b }
