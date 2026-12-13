package e2e

import (
	"bytes"
	"testing"
)

func TestSealOpen(t *testing.T) {
	a, err := Identity(bytes.Repeat([]byte{1}, SeedSize))
	if err != nil {
		t.Fatal(err)
	}
	b, _ := Identity(bytes.Repeat([]byte{2}, SeedSize))
	c, _ := Identity(bytes.Repeat([]byte{3}, SeedSize))
	ap, bp, cp := a.PublicKey().Bytes(), b.PublicKey().Bytes(), c.PublicKey().Bytes()

	box, err := Seal(a, bp, "alice", "bob", "", []byte("secret words"))
	if err != nil {
		t.Fatal(err)
	}
	if bytes.Contains(box, []byte("secret words")) {
		t.Fatal("plaintext in box")
	}
	got, err := Open(b, ap, "alice", "bob", "", box)
	if err != nil || string(got) != "secret words" {
		t.Fatalf("open: %q %v", got, err)
	}
	for name, f := range map[string]func() ([]byte, error){
		"sender":    func() ([]byte, error) { return Open(b, ap, "carol", "bob", "", box) },
		"recipient": func() ([]byte, error) { return Open(b, ap, "alice", "carol", "", box) },
		"room":      func() ([]byte, error) { return Open(b, ap, "alice", "bob", "room", box) },
		"reflected": func() ([]byte, error) { return Open(a, bp, "bob", "alice", "", box) },
		"wrong key": func() ([]byte, error) { return Open(c, ap, "alice", "bob", "", box) },
	} {
		if _, err := f(); err == nil {
			t.Errorf("%s: opened", name)
		}
	}
	if SafetyNumber(ap, bp) != SafetyNumber(bp, ap) || SafetyNumber(ap, bp) == SafetyNumber(ap, cp) {
		t.Error("safety number")
	}
}

func TestProof(t *testing.T) {
	a, _ := Identity(bytes.Repeat([]byte{1}, SeedSize))
	m, _ := Identity(bytes.Repeat([]byte{9}, SeedSize))
	ch, err := NewChallenge()
	if err != nil {
		t.Fatal(err)
	}
	mac, err := Prove(a, "alice", ch.Eph, ch.Nonce)
	if err != nil {
		t.Fatal(err)
	}
	pub := a.PublicKey().Bytes()
	if !ch.Verify(pub, "alice", mac) {
		t.Fatal("honest proof rejected")
	}
	// Knowing only alice's public key is not enough.
	forged, _ := Prove(m, "alice", ch.Eph, ch.Nonce)
	if ch.Verify(pub, "alice", forged) || ch.Verify(pub, "bob", mac) {
		t.Fatal("forged proof accepted")
	}
}
