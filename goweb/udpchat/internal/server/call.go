package server

import (
	"time"

	"horeyeus/udpchat/internal/chat"
	"horeyeus/udpchat/internal/wire"
)

// Calls. Signals ("signal" messages: invite, accept, hangup... sealed end to end like chat
// messages) and media (QUIC datagrams) are passed on only while the other side is online: a
// call is live or it is nothing, so neither is ever queued. The server sees who calls whom and
// how much, never what is said or shown.

// CapCall in "welcome" tells clients that this server carries calls.
const CapCall = "call1"

const (
	mediaRate  = 4 << 20 / 8 // bytes per second per connection: two video streams at our sizes
	mediaBurst = 256 << 10
	signalRate = 20 // signals per second per connection
)

// bucket is a token bucket; the zero value starts empty and fills at once on first use.
type bucket struct {
	tokens float64
	last   time.Time
}

func (b *bucket) take(n, rate, burst float64) bool {
	now := time.Now()
	if b.last.IsZero() {
		b.tokens = burst
	} else {
		b.tokens = min(burst, b.tokens+now.Sub(b.last).Seconds()*rate)
	}
	b.last = now
	if b.tokens < n {
		return false
	}
	b.tokens -= n
	return true
}

// forwardSignal must be called with s.mu held, from handle (so c is logged in).
func (s *Server) forwardSignal(c *conn, m chat.Msg) {
	if !c.signal.take(1, signalRate, 2*signalRate) {
		return
	}
	to := s.users[m.To]
	switch {
	case to == nil || m.To == c.name || len(m.Box) == 0 || len(m.Box) > chat.MaxBox:
		return
	case to.conn == nil:
		e := fail("offline", m.To+" is offline")
		e.To = m.To
		s.sendMsg(c, e)
		return
	}
	s.sendMsg(to.conn, chat.Msg{T: "signal", From: c.name, Box: m.Box})
}

// datagrams passes call media from c to the user named in each datagram.
func (s *Server) datagrams(c *conn) {
	ctx := c.q.Context()
	for {
		b, err := c.q.ReceiveDatagram(ctx)
		if err != nil {
			return
		}
		if len(b) < 3 || b[0] != wire.DatagramCall || len(b) > wire.MaxDatagram {
			continue
		}
		n := int(b[1])
		if n == 0 || 2+n >= len(b) {
			continue
		}
		toName, payload := string(b[2:2+n]), b[2+n:]
		if !c.media.take(float64(len(b)), mediaRate, mediaBurst) {
			continue // over its share: dropped, as UDP would
		}
		s.mu.Lock()
		from := c.name
		var dst *conn
		if u := s.users[toName]; from != "" && s.users[from] != nil && s.users[from].conn == c && u != nil && toName != from {
			dst = u.conn
		}
		s.mu.Unlock()
		if dst == nil || len(from)+2+len(payload) > wire.MaxDatagram {
			continue
		}
		out := make([]byte, 0, 2+len(from)+len(payload))
		out = append(out, wire.DatagramCall, byte(len(from)))
		out = append(out, from...)
		out = append(out, payload...)
		dst.q.SendDatagram(out) // best effort: a full send queue drops it
	}
}
