package relay

import (
	"crypto/ecdsa"
	"crypto/rand"
	"crypto/sha256"
	"crypto/x509"
	"encoding/binary"
	"errors"
	"fmt"
	"net"
	"net/netip"
	"sync"
	"time"
)

// ForwardConn is a net.PacketConn for QUIC that sends every datagram through the relay: WriteTo(p,
// server) reaches the server from the relay's address, and ReadFrom returns the server's replies.
type ForwardConn struct {
	pc    *net.UDPConn
	relay netip.AddrPort
}

// Forward opens a local UDP socket that talks to the relay at relayAddr (host:port).
func Forward(relayAddr string) (*ForwardConn, error) {
	ra, err := net.ResolveUDPAddr("udp", relayAddr)
	if err != nil {
		return nil, err
	}
	pc, err := net.ListenUDP("udp", nil)
	if err != nil {
		return nil, err
	}
	ap := ra.AddrPort()
	return &ForwardConn{pc: pc, relay: netip.AddrPortFrom(ap.Addr().Unmap(), ap.Port())}, nil
}

// ErrDenied is returned by ReadFrom when the relay refuses the session.
type ErrDenied struct{ Reason string }

func (e *ErrDenied) Error() string { return "relay refused: " + e.Reason }

func (c *ForwardConn) ReadFrom(b []byte) (int, net.Addr, error) {
	buf := make([]byte, maxDatagram)
	for {
		n, from, err := c.pc.ReadFromUDPAddrPort(buf)
		if err != nil {
			return 0, nil, err
		}
		if netip.AddrPortFrom(from.Addr().Unmap(), from.Port()) != c.relay {
			continue
		}
		t, body, ok := parse(buf[:n])
		if !ok {
			continue
		}
		if t == tDeny {
			return 0, nil, &ErrDenied{string(body)}
		}
		if t != tFwd {
			continue
		}
		server, ok := getAddr(body)
		if !ok {
			continue
		}
		return copy(b, body[addrLen:]), net.UDPAddrFromAddrPort(server), nil
	}
}

func (c *ForwardConn) WriteTo(p []byte, addr net.Addr) (int, error) {
	to, err := addrPortOf(addr)
	if err != nil {
		return 0, err
	}
	out := putAddr(header(tFwd), to)
	if _, err := c.pc.WriteToUDPAddrPort(append(out, p...), c.relay); err != nil {
		return 0, err
	}
	return len(p), nil
}

func (c *ForwardConn) Close() error                       { return c.pc.Close() }
func (c *ForwardConn) LocalAddr() net.Addr                { return c.pc.LocalAddr() }
func (c *ForwardConn) SetDeadline(t time.Time) error      { return c.pc.SetDeadline(t) }
func (c *ForwardConn) SetReadDeadline(t time.Time) error  { return c.pc.SetReadDeadline(t) }
func (c *ForwardConn) SetWriteDeadline(t time.Time) error { return c.pc.SetWriteDeadline(t) }

// TunnelConn is the chat server's side of a tunnel: QUIC reads the datagrams clients sent to the public
// port, with the clients' addresses, and its replies go back through the relay.
type TunnelConn struct {
	pc    *net.UDPConn
	relay netip.AddrPort
	key   *ecdsa.PrivateKey
	spki  []byte
	fp    string
	port  int

	mu       sync.Mutex
	lastKeep time.Time
	closed   chan struct{}
}

// Register proves to the relay at relayAddr that this server holds key (whose fingerprint is fp) and
// returns the connection and the public port the relay keeps for that key.
func Register(relayAddr string, key *ecdsa.PrivateKey, fp string) (*TunnelConn, error) {
	ra, err := net.ResolveUDPAddr("udp", relayAddr)
	if err != nil {
		return nil, err
	}
	spki, err := x509.MarshalPKIXPublicKey(&key.PublicKey)
	if err != nil {
		return nil, err
	}
	pc, err := net.ListenUDP("udp", nil)
	if err != nil {
		return nil, err
	}
	ap := ra.AddrPort()
	c := &TunnelConn{pc: pc, relay: netip.AddrPortFrom(ap.Addr().Unmap(), ap.Port()), key: key, spki: spki, fp: fp,
		closed: make(chan struct{})}
	port, err := c.handshake(10 * time.Second)
	if err != nil {
		pc.Close()
		return nil, err
	}
	c.port, c.lastKeep = port, time.Now()
	go c.keepalive()
	return c, nil
}

// PublicPort is the relay port clients connect to.
func (c *TunnelConn) PublicPort() int { return c.port }

func (c *TunnelConn) send(t byte, body []byte) error {
	_, err := c.pc.WriteToUDPAddrPort(append(header(t), body...), c.relay)
	return err
}

func (c *TunnelConn) proof(nonce []byte) []byte {
	digest := sha256.Sum256(ProofMessage(nonce, c.fp))
	sig, _ := ecdsa.SignASN1(rand.Reader, c.key, digest[:])
	body := append([]byte{}, nonce...)
	body = binary.BigEndian.AppendUint16(body, uint16(len(c.spki)))
	body = append(body, c.spki...)
	return append(body, sig...)
}

// handshake runs hello -> nonce -> proof -> ready before QUIC reads from the socket.
func (c *TunnelConn) handshake(limit time.Duration) (int, error) {
	deadline := time.Now().Add(limit)
	buf := make([]byte, maxDatagram)
	for attempt := 0; time.Now().Before(deadline); attempt++ {
		c.send(tHello, []byte(c.fp))
		c.pc.SetReadDeadline(time.Now().Add(2 * time.Second))
		for {
			n, from, err := c.pc.ReadFromUDPAddrPort(buf)
			if err != nil {
				break // timeout: say hello again
			}
			if netip.AddrPortFrom(from.Addr().Unmap(), from.Port()) != c.relay {
				continue
			}
			t, body, ok := parse(buf[:n])
			switch {
			case !ok:
			case t == tNonce && len(body) == 32:
				c.send(tProve, c.proof(body))
			case t == tReady && len(body) == 2:
				c.pc.SetReadDeadline(time.Time{})
				return int(binary.BigEndian.Uint16(body)), nil
			case t == tDeny:
				c.pc.SetReadDeadline(time.Time{})
				return 0, &ErrDenied{string(body)}
			}
		}
	}
	c.pc.SetReadDeadline(time.Time{})
	return 0, errors.New("relay did not answer")
}

// keepalive keeps the router's mapping and the relay's registration fresh; if the relay forgets the
// server (restart), ReadFrom registers again when it sees the refusal.
func (c *TunnelConn) keepalive() {
	t := time.NewTicker(20 * time.Second)
	defer t.Stop()
	for {
		select {
		case <-c.closed:
			return
		case <-t.C:
			c.send(tKeep, nil)
		}
	}
}

func (c *TunnelConn) ReadFrom(b []byte) (int, net.Addr, error) {
	buf := make([]byte, maxDatagram)
	for {
		n, from, err := c.pc.ReadFromUDPAddrPort(buf)
		if err != nil {
			return 0, nil, err
		}
		if netip.AddrPortFrom(from.Addr().Unmap(), from.Port()) != c.relay {
			continue
		}
		t, body, ok := parse(buf[:n])
		if !ok {
			continue
		}
		switch t {
		case tTun:
			client, ok := getAddr(body)
			if !ok {
				continue
			}
			return copy(b, body[addrLen:]), net.UDPAddrFromAddrPort(client), nil
		case tKeep:
			c.mu.Lock()
			c.lastKeep = time.Now()
			c.mu.Unlock()
		case tDeny:
			c.send(tHello, []byte(c.fp)) // forgotten (relay restart): register again
		case tNonce:
			if len(body) == 32 {
				c.send(tProve, c.proof(body))
			}
		case tReady:
			// The same port again: nothing changes for clients.
		}
	}
}

func (c *TunnelConn) WriteTo(p []byte, addr net.Addr) (int, error) {
	to, err := addrPortOf(addr)
	if err != nil {
		return 0, err
	}
	out := putAddr(header(tTun), to)
	if _, err := c.pc.WriteToUDPAddrPort(append(out, p...), c.relay); err != nil {
		return 0, err
	}
	return len(p), nil
}

func (c *TunnelConn) Close() error {
	select {
	case <-c.closed:
	default:
		close(c.closed)
	}
	return c.pc.Close()
}
func (c *TunnelConn) LocalAddr() net.Addr                { return c.pc.LocalAddr() }
func (c *TunnelConn) SetDeadline(t time.Time) error      { return c.pc.SetDeadline(t) }
func (c *TunnelConn) SetReadDeadline(t time.Time) error  { return c.pc.SetReadDeadline(t) }
func (c *TunnelConn) SetWriteDeadline(t time.Time) error { return c.pc.SetWriteDeadline(t) }

func (c *TunnelConn) String() string {
	return fmt.Sprintf("tunnel %s via %s port %d", c.fp, c.relay, c.port)
}
