// Package chat is the protocol between the app and the server, and the app's
// state. It is pure Go so that the tests can drive it natively.
package chat

import "regexp"

// Msg is every message between app and server, sent as JSON.
type Msg struct {
	T     string     `json:"t"`
	Name  string     `json:"name,omitempty"`
	Pub   []byte     `json:"pub,omitempty"`
	Eph   []byte     `json:"eph,omitempty"`
	Nonce []byte     `json:"nonce,omitempty"`
	Mac   []byte     `json:"mac,omitempty"`
	Room  string     `json:"room,omitempty"`
	ID    string     `json:"id,omitempty"`
	From  string     `json:"from,omitempty"`
	To    string     `json:"to,omitempty"`
	Box   []byte     `json:"box,omitempty"`
	Seq   uint64     `json:"seq,omitempty"`
	Code  string     `json:"code,omitempty"`
	Text  string     `json:"text,omitempty"`
	Users []UserInfo `json:"users,omitempty"`
	// Members is the member list of Room.
	Members []string `json:"members,omitempty"`
	// Caps, in "welcome", lists what the server supports beyond chat ("call1": calls).
	Caps []string `json:"caps,omitempty"`
}

type UserInfo struct {
	Name   string `json:"name"`
	Pub    []byte `json:"pub"`
	Online bool   `json:"online"`
}

const (
	// MaxText keeps any message, once encrypted and encoded, under 64 KiB.
	MaxText = 4096
	MaxBox  = 40 << 10
	MaxID   = 32
)

var nameRE = regexp.MustCompile(`^[a-z0-9_.-]{1,32}$`)

// ValidName applies to user and room names.
func ValidName(s string) bool { return nameRE.MatchString(s) }
