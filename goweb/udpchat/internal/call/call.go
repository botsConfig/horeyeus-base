// Package call is the call layer shared by every Driftline client (spec: design/CALLS.md).
//
// Signals (invite, accept, hangup...) are sealed end to end like chat messages, with the
// pseudo-room "#call" so a signal can never be replayed as a message. Each side picks a random
// media key per call and sends it inside its signal; media packets are AES-256-GCM with that key.
package call

import (
	"crypto/aes"
	"crypto/cipher"
	"crypto/ecdh"
	"crypto/rand"
	"encoding/base64"
	"encoding/binary"
	"encoding/json"
	"errors"

	"horeyeus/udpchat/internal/e2e"
	"horeyeus/udpchat/internal/wire"
)

// Room is the associated-data room of sealed signals.
const Room = "#call"

const (
	OpInvite  = "invite"
	OpRinging = "ringing"
	OpAccept  = "accept"
	OpDecline = "decline"
	OpBusy    = "busy"
	OpHangup  = "hangup"
	OpMedia   = "media" // the sender turned video on or off
)

// Signal is the sealed body of a "signal" message.
type Signal struct {
	V     int    `json:"v"`
	ID    string `json:"id"` // base64url of 16 random bytes, the same for both sides
	Op    string `json:"op"`
	Video bool   `json:"video,omitempty"`
	Key   []byte `json:"key,omitempty"` // the sender's 32-byte media key (invite, accept)
	TS    int64  `json:"ts"`
}

func NewID() string {
	b := make([]byte, 16)
	rand.Read(b)
	return base64.RawURLEncoding.EncodeToString(b)
}

func NewKey() []byte {
	b := make([]byte, 32)
	rand.Read(b)
	return b
}

func SealSignal(priv *ecdh.PrivateKey, peer []byte, from, to string, s Signal) ([]byte, error) {
	s.V = 1
	plain, err := json.Marshal(s)
	if err != nil {
		return nil, err
	}
	return e2e.Seal(priv, peer, from, to, Room, plain)
}

func OpenSignal(priv *ecdh.PrivateKey, peer []byte, from, to string, box []byte) (Signal, error) {
	var s Signal
	plain, err := e2e.Open(priv, peer, from, to, Room, box)
	if err != nil {
		return s, err
	}
	if err := json.Unmarshal(plain, &s); err != nil || s.V != 1 || s.ID == "" {
		return s, errors.New("bad signal")
	}
	if s.Key != nil && len(s.Key) != 32 {
		return s, errors.New("bad media key")
	}
	return s, nil
}

// Tag is the 4 bytes of the call id that start every media packet.
func Tag(id string) ([4]byte, error) {
	var t [4]byte
	raw, err := base64.RawURLEncoding.DecodeString(id)
	if err != nil || len(raw) != 16 {
		return t, errors.New("bad call id")
	}
	copy(t[:], raw)
	return t, nil
}

var mediaAD = []byte("goudp media v1")

// Media seals one direction of a call.
type Media struct {
	tag  [4]byte
	aead cipher.AEAD
}

func NewMedia(id string, key []byte) (*Media, error) {
	t, err := Tag(id)
	if err != nil {
		return nil, err
	}
	b, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	g, err := cipher.NewGCM(b)
	if err != nil {
		return nil, err
	}
	return &Media{t, g}, nil
}

// Seal makes a payload: tag, 8-byte sequence, ciphertext. seq must never repeat for a key.
func (m *Media) Seal(seq uint64, plain []byte) []byte {
	out := make([]byte, 12, 12+len(plain)+16)
	copy(out, m.tag[:])
	binary.BigEndian.PutUint64(out[4:], seq)
	return m.aead.Seal(out, out[:12], plain, mediaAD)
}

// Open returns the sequence number and plaintext of a payload.
func (m *Media) Open(p []byte) (uint64, []byte, error) {
	if len(p) < 12+16 || [4]byte(p[:4]) != m.tag {
		return 0, nil, errors.New("not this call")
	}
	plain, err := m.aead.Open(nil, p[:12], p[12:], mediaAD)
	if err != nil {
		return 0, nil, err
	}
	return binary.BigEndian.Uint64(p[4:12]), plain, nil
}

// Datagram wraps a payload for the server: DatagramCall, len(name), name, payload.
func Datagram(name string, payload []byte) []byte {
	out := append([]byte{wire.DatagramCall, byte(len(name))}, name...)
	return append(out, payload...)
}

// ParseDatagram splits what the server delivers into the sender's name and the payload.
func ParseDatagram(b []byte) (string, []byte, bool) {
	if len(b) < 3 || b[0] != wire.DatagramCall || int(b[1]) == 0 || 2+int(b[1]) >= len(b) {
		return "", nil, false
	}
	return string(b[2 : 2+int(b[1])]), b[2+int(b[1]):], true
}

// Media packet kinds (first plaintext byte).
const (
	KindAudio = 1 // u32 index of the first sample, then 16 kHz mono mu-law samples
	KindVideo = 2 // u32 frame, u8 fragment, u8 count, u16 width, u16 height, JPEG bytes
)

const (
	AudioRate     = 16000
	AudioFrame    = 320 // samples per packet: 20 ms
	VideoFragment = 900 // JPEG bytes per packet
	MaxFragments  = 64
)

func AudioPacket(index uint32, ulaw []byte) []byte {
	out := []byte{KindAudio, 0, 0, 0, 0}
	binary.BigEndian.PutUint32(out[1:], index)
	return append(out, ulaw...)
}

// VideoPackets splits one JPEG frame into packets.
func VideoPackets(frame uint32, w, h int, jpeg []byte) [][]byte {
	n := (len(jpeg) + VideoFragment - 1) / VideoFragment
	if n == 0 || n > MaxFragments {
		return nil
	}
	var out [][]byte
	for i := 0; i < n; i++ {
		p := make([]byte, 11, 11+VideoFragment)
		p[0] = KindVideo
		binary.BigEndian.PutUint32(p[1:], frame)
		p[5], p[6] = byte(i), byte(n)
		binary.BigEndian.PutUint16(p[7:], uint16(w))
		binary.BigEndian.PutUint16(p[9:], uint16(h))
		out = append(out, append(p, jpeg[i*VideoFragment:min(len(jpeg), (i+1)*VideoFragment)]...))
	}
	return out
}

// Linear16ToULaw is G.711 mu-law.
func Linear16ToULaw(s int16) byte {
	const bias, clip = 0x84, 32635
	v := int(s)
	sign := 0
	if v < 0 {
		v, sign = -v, 0x80
	}
	v = min(v, clip) + bias
	exp := 7
	for mask := 0x4000; v&mask == 0 && exp > 0; mask >>= 1 {
		exp--
	}
	mant := (v >> (exp + 3)) & 0x0f
	return ^byte(sign | exp<<4 | mant)
}

func ULawToLinear16(u byte) int16 {
	u = ^u
	t := (int(u&0x0f)<<3 + 0x84) << ((u & 0x70) >> 4)
	if u&0x80 != 0 {
		return int16(0x84 - t)
	}
	return int16(t - 0x84)
}
