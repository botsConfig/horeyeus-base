// Package mesh is the serverless Driftline network (design/MESH.md): every app is a node that
// finds others through a Kademlia-style directory, talks QUIC, keeps mail for offline friends and
// relays for peers that cannot be reached.
package mesh

import (
	"crypto/ecdh"
	"crypto/ed25519"
	"crypto/hkdf"
	"crypto/rand"
	"crypto/sha256"
	"crypto/tls"
	"crypto/x509"
	"encoding/base32"
	"errors"
	"math/big"
	"strings"
	"time"

	"horeyeus/udpchat/internal/e2e"
)

// ID is a node ID: SHA-256 of the node's Ed25519 public key.
type ID [32]byte

var b32 = base32.StdEncoding.WithPadding(base32.NoPadding)

func (id ID) String() string { return "dl1" + strings.ToLower(b32.EncodeToString(id[:])) }

func (id ID) Short() string { return id.String()[:11] }

func ParseID(s string) (ID, error) {
	var id ID
	s = strings.TrimSpace(strings.ToLower(s))
	if !strings.HasPrefix(s, "dl1") {
		return id, errors.New("a Driftline ID starts with dl1")
	}
	raw, err := b32.DecodeString(strings.ToUpper(s[3:]))
	if err != nil || len(raw) != len(id) {
		return id, errors.New("not a Driftline ID")
	}
	copy(id[:], raw)
	return id, nil
}

func (id ID) MarshalText() ([]byte, error) { return []byte(id.String()), nil }

func (id *ID) UnmarshalText(b []byte) error {
	v, err := ParseID(string(b))
	*id = v
	return err
}

// Xor distance for the directory.
func (id ID) Xor(o ID) (d ID) {
	for i := range id {
		d[i] = id[i] ^ o[i]
	}
	return
}

// Less compares distances.
func (id ID) Less(o ID) bool {
	for i := range id {
		if id[i] != o[i] {
			return id[i] < o[i]
		}
	}
	return false
}

func IDOf(pub ed25519.PublicKey) ID { return sha256.Sum256(pub) }

// Identity is a user's keys, all derived from one 32-byte seed.
type Identity struct {
	Sign ed25519.PrivateKey
	Box  *ecdh.PrivateKey // X25519, the same derivation as e2e.Identity
	ID   ID
	cert tls.Certificate
}

func NewIdentity(seed []byte) (*Identity, error) {
	if len(seed) != 32 {
		return nil, errors.New("seed must be 32 bytes")
	}
	s, err := hkdf.Key(sha256.New, seed, nil, "dlmesh sign v1", ed25519.SeedSize)
	if err != nil {
		return nil, err
	}
	box, err := e2e.Identity(seed)
	if err != nil {
		return nil, err
	}
	sign := ed25519.NewKeyFromSeed(s)
	id := &Identity{Sign: sign, Box: box, ID: IDOf(sign.Public().(ed25519.PublicKey))}
	t := &x509.Certificate{
		SerialNumber: big.NewInt(1),
		NotBefore:    time.Unix(0, 0),
		NotAfter:     time.Date(2100, 1, 1, 0, 0, 0, 0, time.UTC),
	}
	der, err := x509.CreateCertificate(rand.Reader, t, t, sign.Public(), sign)
	if err != nil {
		return nil, err
	}
	id.cert = tls.Certificate{Certificate: [][]byte{der}, PrivateKey: sign}
	return id, nil
}

// peerID reads the node ID from a peer's certificate.
func peerID(raw [][]byte) (ID, error) {
	if len(raw) == 0 {
		return ID{}, errors.New("no certificate")
	}
	c, err := x509.ParseCertificate(raw[0])
	if err != nil {
		return ID{}, err
	}
	pub, ok := c.PublicKey.(ed25519.PublicKey)
	if !ok {
		return ID{}, errors.New("certificate is not Ed25519")
	}
	return IDOf(pub), nil
}
