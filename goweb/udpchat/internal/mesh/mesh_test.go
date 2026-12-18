package mesh

import (
	"bytes"
	"fmt"
	"sync"
	"testing"
	"time"
)

type inbox struct {
	mu   sync.Mutex
	msgs []string
	dgs  []string
}

func (b *inbox) has(s string) bool {
	b.mu.Lock()
	defer b.mu.Unlock()
	for _, m := range append(b.msgs, b.dgs...) {
		if m == s {
			return true
		}
	}
	return false
}

func seed(i int) []byte { return bytes.Repeat([]byte{byte(i + 1)}, 32) }

func start(t *testing.T, i int, boot []string, mod func(*Config)) (*Node, *inbox) {
	t.Helper()
	in := &inbox{}
	cfg := Config{Seed: seed(i), Name: fmt.Sprintf("n%d", i), Listen: "127.0.0.1:0", Relay: true, Bootstrap: boot,
		DataDir: t.TempDir(), PublicAddrs: nil,
		OnMessage: func(from ID, kind string, box []byte) {
			in.mu.Lock()
			in.msgs = append(in.msgs, kind+":"+string(box))
			in.mu.Unlock()
		},
		OnDatagram: func(from ID, p []byte) {
			in.mu.Lock()
			in.dgs = append(in.dgs, "dg:"+string(p))
			in.mu.Unlock()
		}}
	if mod != nil {
		mod(&cfg)
	}
	n, err := Start(cfg)
	if err != nil {
		t.Fatal(err)
	}
	// On loopback the "seen" address is the real one; announce it explicitly for the test.
	if !cfg.NoAddrs {
		n.SetPublicAddrs([]string{fmt.Sprintf("127.0.0.1:%d", n.Port())})
	}
	t.Cleanup(n.Close)
	return n, in
}

func wait(t *testing.T, what string, cond func() bool) {
	t.Helper()
	for end := time.Now().Add(20 * time.Second); time.Now().Before(end); time.Sleep(50 * time.Millisecond) {
		if cond() {
			return
		}
	}
	t.Fatalf("timed out: %s", what)
}

func TestIDText(t *testing.T) {
	id, _ := NewIdentity(seed(0))
	back, err := ParseID(id.ID.String())
	if err != nil || back != id.ID {
		t.Fatal(err)
	}
	if _, err := ParseID("dl1zzzz"); err == nil {
		t.Fatal("bad id accepted")
	}
}

func TestMesh(t *testing.T) {
	first, _ := start(t, 0, nil, nil)
	boot := []string{fmt.Sprintf("127.0.0.1:%d", first.Port())}
	var nodes []*Node
	var boxes []*inbox
	for i := 1; i <= 6; i++ {
		n, in := start(t, i, boot, nil)
		nodes, boxes = append(nodes, n), append(boxes, in)
	}
	a, f := nodes[0], nodes[5]
	// Everyone has published; a finds f through the directory, not through a shared connection.
	wait(t, "a resolves f", func() bool { return a.Resolve(f.ID.ID) != nil })
	how, err := a.Send(f.ID.ID, "msg", []byte("hello f"))
	if err != nil || how != "direct" {
		t.Fatalf("send: %s %v", how, err)
	}
	wait(t, "f receives", func() bool { return boxes[5].has("msg:hello f") })

	// Mail for a node that is offline waits near it and arrives when it comes back.
	offSeed := 20
	off, _ := start(t, offSeed, boot, nil)
	offID := off.ID.ID
	wait(t, "a resolves off", func() bool { return a.Resolve(offID) != nil })
	off.Close()
	time.Sleep(300 * time.Millisecond)
	// Its record still lists the dead address: delivery falls back to the mailboxes.
	how, err = a.Send(offID, "msg", []byte("while you were away"))
	if err != nil || how != "mailbox" {
		t.Fatalf("offline send: %s %v", how, err)
	}
	back, backIn := start(t, offSeed, boot, nil)
	_ = back
	wait(t, "mail fetched on return", func() bool { return backIn.has("msg:while you were away") })

	// A node nobody can dial (carrier NAT) is reached through a relay it picked.
	hidden, hiddenIn := start(t, 30, boot, func(c *Config) { c.NoAddrs, c.NoDialback, c.Relay = true, true, false })
	wait(t, "hidden has a relay", func() bool { return len(hidden.Self().Relays) > 0 })
	hidden.publish()
	wait(t, "a resolves hidden with relays", func() bool {
		r := a.Resolve(hidden.ID.ID)
		return r != nil && len(r.Relays) > 0
	})
	how, err = a.Send(hidden.ID.ID, "msg", []byte("via relay"))
	if err != nil || (how != "relayed" && how != "direct") {
		t.Fatalf("relay send: %s %v", how, err)
	}
	wait(t, "hidden receives", func() bool { return hiddenIn.has("msg:via relay") })

	// Call media to the hidden node: a datagram through the relay (or direct after punching).
	wait(t, "datagram arrives", func() bool {
		a.SendDatagram(hidden.ID.ID, []byte("media"))
		return hiddenIn.has("dg:media")
	})

	// A forged record is refused.
	r := f.Self()
	r.Name = "mallory"
	if err := a.learn(&r, time.Now()); err == nil {
		t.Fatal("tampered record accepted")
	}
}
