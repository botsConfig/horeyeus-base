package mesh

import (
	"crypto/ed25519"
	"crypto/sha256"
	"encoding/json"
	"errors"
	"time"
)

// Record is a node's signed directory entry.
type Record struct {
	ID      ID       `json:"id"`
	SignPub []byte   `json:"sign_pub"`
	BoxPub  []byte   `json:"box_pub"`
	Name    string   `json:"name,omitempty"`
	Addrs   []string `json:"addrs,omitempty"`
	Relays  []ID     `json:"relays,omitempty"`
	Seq     uint64   `json:"seq"`
	Expires int64    `json:"expires"`
	Sig     []byte   `json:"sig,omitempty"`
}

const (
	recordTTL   = 2 * time.Hour
	maxAddrs    = 8
	maxRelays   = 4
	maxNameLen  = 64
	maxRecordSz = 4096
)

func (r *Record) digest() []byte {
	c := *r
	c.Sig = nil
	b, _ := json.Marshal(c)
	h := sha256.Sum256(append([]byte("dlmesh record v1\n"), b...))
	return h[:]
}

func (r *Record) sign(id *Identity) {
	r.Sig = ed25519.Sign(id.Sign, r.digest())
}

// Valid checks the signature, the ID and the limits.
func (r *Record) Valid(now time.Time) error {
	if len(r.SignPub) != ed25519.PublicKeySize || IDOf(r.SignPub) != r.ID {
		return errors.New("record key does not match its ID")
	}
	if len(r.BoxPub) != 32 || len(r.Addrs) > maxAddrs || len(r.Relays) > maxRelays || len(r.Name) > maxNameLen {
		return errors.New("record out of limits")
	}
	if r.Expires < now.Unix() || r.Expires > now.Add(2*recordTTL).Unix() {
		return errors.New("record expired")
	}
	if !ed25519.Verify(r.SignPub, r.digest(), r.Sig) {
		return errors.New("bad record signature")
	}
	return nil
}
