// Package wire holds what the server and the helper share: limits, framing,
// the goudp URL and the key fingerprint.
package wire

import (
	"crypto/sha256"
	"encoding/base64"
	"encoding/binary"
	"errors"
	"fmt"
	"io"
	"net"
	"net/url"
	"strings"
	"time"
)

const (
	ALPN       = "goudp/1"
	MaxMessage = 64 << 10
	MaxApp     = 64 << 20

	KeepAlive   = 10 * time.Second
	IdleTimeout = 30 * time.Second
)

// Frame types. A frame is a 4-byte big-endian length, one type byte, the body.
const (
	TypeHello  = 'H' // client -> server: opens the stream, empty body
	TypeGetApp = 'G' // client -> server: request the app, empty body
	TypeApp    = 'A' // server -> client: 32-byte SHA-256, then app.wasm
	TypeMsg    = 'M' // both ways: opaque message, at most MaxMessage
)

var ErrFrameSize = errors.New("frame size out of range")

// WriteFrame writes one frame; the parts are concatenated into the body.
func WriteFrame(w io.Writer, typ byte, parts ...[]byte) error {
	n := 1
	for _, p := range parts {
		n += len(p)
	}
	var hdr [5]byte
	binary.BigEndian.PutUint32(hdr[:4], uint32(n))
	hdr[4] = typ
	if _, err := w.Write(hdr[:]); err != nil {
		return err
	}
	for _, p := range parts {
		if _, err := w.Write(p); err != nil {
			return err
		}
	}
	return nil
}

// ReadFrame reads one frame whose body is at most max bytes.
func ReadFrame(r io.Reader, max int) (byte, []byte, error) {
	var hdr [4]byte
	if _, err := io.ReadFull(r, hdr[:]); err != nil {
		return 0, nil, err
	}
	n := binary.BigEndian.Uint32(hdr[:])
	if n < 1 || uint64(n) > uint64(max)+1 {
		return 0, nil, ErrFrameSize
	}
	b := make([]byte, n)
	if _, err := io.ReadFull(r, b); err != nil {
		return 0, nil, err
	}
	return b[0], b[1:], nil
}

// Fingerprint is base64url(SHA-256(SubjectPublicKeyInfo)) without padding.
func Fingerprint(spki []byte) string {
	h := sha256.Sum256(spki)
	return base64.RawURLEncoding.EncodeToString(h[:])
}

// ParseURL splits goudp://host:port/<FP>.
func ParseURL(s string) (addr, fp string, err error) {
	u, err := url.Parse(s)
	if err != nil {
		return "", "", errors.New("invalid URL")
	}
	if u.Scheme != "goudp" || u.User != nil || u.RawQuery != "" || u.Fragment != "" {
		return "", "", errors.New("URL must be goudp://host:port/<fingerprint>")
	}
	host, port, err := net.SplitHostPort(u.Host)
	if err != nil || host == "" || port == "" {
		return "", "", errors.New("URL needs host:port")
	}
	fp = strings.TrimPrefix(u.Path, "/")
	raw, err := base64.RawURLEncoding.Strict().DecodeString(fp)
	if err != nil || len(raw) != sha256.Size {
		return "", "", fmt.Errorf("URL needs a %d-byte base64url fingerprint", sha256.Size)
	}
	return u.Host, fp, nil
}

// RelayPacketSize is the QUIC packet size through a relay: payload plus relay header fit any path.
const RelayPacketSize = 1200

// Call media travels in QUIC datagrams (RFC 9221), one per packet:
//
//	client -> server: DatagramCall, len(to) byte, to, payload
//	server -> client: DatagramCall, len(from) byte, from, payload
//
// The payload is end-to-end encrypted by the callers; the server only swaps the name.
const (
	DatagramCall = 0x01
	// MaxDatagram fits a QUIC packet of RelayPacketSize with its headers.
	MaxDatagram = 1150
)
