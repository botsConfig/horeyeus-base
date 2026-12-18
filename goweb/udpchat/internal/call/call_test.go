package call

import (
	"bytes"
	"crypto/ecdh"
	"encoding/hex"
	"testing"

	"horeyeus/udpchat/internal/e2e"
)

func TestSignalsMediaAndULaw(t *testing.T) {
	a, _ := e2e.Identity(bytes.Repeat([]byte{1}, 32))
	b, _ := e2e.Identity(bytes.Repeat([]byte{2}, 32))
	id := NewID()
	box, err := SealSignal(a, b.PublicKey().Bytes(), "alice", "bob", Signal{ID: id, Op: OpInvite, Video: true, Key: NewKey()})
	if err != nil {
		t.Fatal(err)
	}
	s, err := OpenSignal(b, a.PublicKey().Bytes(), "alice", "bob", box)
	if err != nil || s.Op != OpInvite || !s.Video {
		t.Fatal(s, err)
	}
	// A sealed chat message is not a signal and the other way round.
	if _, err := e2e.Open(b, a.PublicKey().Bytes(), "alice", "bob", "", box); err == nil {
		t.Fatal("signal opened as a message")
	}
	m, _ := NewMedia(id, s.Key)
	p := m.Seal(7, AudioPacket(320, make([]byte, AudioFrame)))
	seq, plain, err := m.Open(p)
	if err != nil || seq != 7 || plain[0] != KindAudio {
		t.Fatal(err)
	}
	p[20] ^= 1
	if _, _, err := m.Open(p); err == nil {
		t.Fatal("tampered packet opened")
	}
	for _, v := range []int16{0, 1000, -1000, 32767, -32768} {
		if d := int(ULawToLinear16(Linear16ToULaw(v))) - int(v); d > 1100 || d < -1100 {
			t.Errorf("mu-law %d -> %d", v, ULawToLinear16(Linear16ToULaw(v)))
		}
	}
	if len(VideoPackets(1, 320, 240, make([]byte, 2000))) != 3 {
		t.Error("fragments")
	}
	_ = ecdh.X25519
}

// TestVectors prints fixed values the Rust client checks (driftline-desktop/src/call.rs).
func TestVectors(t *testing.T) {
	key := bytes.Repeat([]byte{0x42}, 32)
	id := "AAECAwQFBgcICQoLDA0ODw" // bytes 0..15
	m, err := NewMedia(id, key)
	if err != nil {
		t.Fatal(err)
	}
	got := hex.EncodeToString(m.Seal(5, []byte("hello media")))
	t.Logf("media vector: %s", got)
	if Linear16ToULaw(1000) != 0xce || Linear16ToULaw(-1000) != 0x4e || ULawToLinear16(0xce) != 988 {
		t.Errorf("mu-law vector: %x %x %d", Linear16ToULaw(1000), Linear16ToULaw(-1000), ULawToLinear16(0xce))
	}
}
