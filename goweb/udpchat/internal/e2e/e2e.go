// Package e2e is the end-to-end layer: X25519 identity keys, HKDF,
// AES-256-GCM messages, safety numbers and the server login proof.
package e2e

import (
	"bytes"
	"crypto/aes"
	"crypto/cipher"
	"crypto/ecdh"
	"crypto/hkdf"
	"crypto/hmac"
	"crypto/rand"
	"crypto/sha256"
	"encoding/binary"
	"errors"
	"fmt"
	"strings"
)

const SeedSize = 32

// Identity derives the X25519 private key from the identity seed.
func Identity(seed []byte) (*ecdh.PrivateKey, error) {
	if len(seed) != SeedSize {
		return nil, errors.New("identity seed must be 32 bytes")
	}
	k, err := hkdf.Key(sha256.New, seed, nil, "goudp identity v1", 32)
	if err != nil {
		return nil, err
	}
	return ecdh.X25519().NewPrivateKey(k)
}

// frame length-prefixes every field so that no two inputs encode alike.
func frame(fields ...[]byte) []byte {
	var out []byte
	for _, f := range fields {
		out = binary.BigEndian.AppendUint32(out, uint32(len(f)))
		out = append(out, f...)
	}
	return out
}

func ordered(a, b []byte) ([]byte, []byte) {
	if bytes.Compare(a, b) > 0 {
		return b, a
	}
	return a, b
}

func shared(priv *ecdh.PrivateKey, peer, salt []byte, info string) ([]byte, error) {
	pub, err := ecdh.X25519().NewPublicKey(peer)
	if err != nil {
		return nil, err
	}
	s, err := priv.ECDH(pub)
	if err != nil {
		return nil, err
	}
	return hkdf.Key(sha256.New, s, salt, info, 32)
}

func aead(priv *ecdh.PrivateKey, peer []byte) (cipher.AEAD, error) {
	a, b := ordered(priv.PublicKey().Bytes(), peer)
	key, err := shared(priv, peer, nil, "goudp msg v1"+string(frame(a, b)))
	if err != nil {
		return nil, err
	}
	block, err := aes.NewCipher(key)
	if err != nil {
		return nil, err
	}
	return cipher.NewGCMWithRandomNonce(block)
}

func additional(from, to, room string) []byte {
	return frame([]byte("goudp msg v1"), []byte(from), []byte(to), []byte(room))
}

// Seal encrypts plaintext for peer. room is "" for a direct message.
func Seal(priv *ecdh.PrivateKey, peer []byte, from, to, room string, plaintext []byte) ([]byte, error) {
	g, err := aead(priv, peer)
	if err != nil {
		return nil, err
	}
	return g.Seal(nil, nil, plaintext, additional(from, to, room)), nil
}

// Open decrypts a message from peer; from, to and room must match Seal.
func Open(priv *ecdh.PrivateKey, peer []byte, from, to, room string, box []byte) ([]byte, error) {
	g, err := aead(priv, peer)
	if err != nil {
		return nil, err
	}
	return g.Open(nil, nil, box, additional(from, to, room))
}

// SafetyNumber is the same for both sides of a conversation.
func SafetyNumber(a, b []byte) string {
	a, b = ordered(a, b)
	h := sha256.Sum256(frame([]byte("goudp safety v1"), a, b))
	groups := make([]string, 6)
	for i := range groups {
		var v uint64
		for _, c := range h[i*5 : i*5+5] {
			v = v<<8 | uint64(c)
		}
		groups[i] = fmt.Sprintf("%05d", v%100000)
	}
	return strings.Join(groups, " ")
}

// Challenge is the server's side of the login proof: an ephemeral key and a
// nonce. Only the holder of the identity private key can answer it.
type Challenge struct {
	priv  *ecdh.PrivateKey
	Eph   []byte
	Nonce []byte
}

func NewChallenge() (*Challenge, error) {
	k, err := ecdh.X25519().GenerateKey(rand.Reader)
	if err != nil {
		return nil, err
	}
	n := make([]byte, 32)
	rand.Read(n)
	return &Challenge{priv: k, Eph: k.PublicKey().Bytes(), Nonce: n}, nil
}

func proof(key []byte, name string, pub, eph, nonce []byte) []byte {
	m := hmac.New(sha256.New, key)
	m.Write(frame([]byte(name), pub, eph, nonce))
	return m.Sum(nil)
}

// Prove answers a challenge as the owner of priv asking for name.
func Prove(priv *ecdh.PrivateKey, name string, eph, nonce []byte) ([]byte, error) {
	key, err := shared(priv, eph, nonce, "goudp auth v1")
	if err != nil {
		return nil, err
	}
	return proof(key, name, priv.PublicKey().Bytes(), eph, nonce), nil
}

// Verify checks a proof made by the owner of pub.
func (c *Challenge) Verify(pub []byte, name string, mac []byte) bool {
	key, err := shared(c.priv, pub, c.Nonce, "goudp auth v1")
	if err != nil {
		return false
	}
	return hmac.Equal(mac, proof(key, name, pub, c.Eph, c.Nonce))
}
