package relay

import (
	"crypto/ecdsa"
	"crypto/rand"
	"crypto/sha256"
	"crypto/x509"
	"encoding/binary"
	"encoding/json"
	"errors"
	"log"
	"net"
	"net/netip"
	"os"
	"path/filepath"
	"sync"
	"time"

	"horeyeus/udpchat/internal/wire"
)

// Limits of the relay. Zero fields take the defaults.
type Limits struct {
	ForwardsPerIP int // forwarding sessions of one client IP
	Forwards      int // forwarding sessions in total
	TunnelsPerIP  int // registered servers behind one IP
	Tunnels       int // ports handed out in total, ever (they stay with their key)
	BytesPerSec   int // per session, each direction
}

func (l Limits) withDefaults() Limits {
	if l.ForwardsPerIP <= 0 {
		l.ForwardsPerIP = 16
	}
	if l.Forwards <= 0 {
		l.Forwards = 4000
	}
	if l.TunnelsPerIP <= 0 {
		l.TunnelsPerIP = 5
	}
	if l.Tunnels <= 0 {
		l.Tunnels = 2000
	}
	if l.BytesPerSec <= 0 {
		l.BytesPerSec = 2 << 20
	}
	return l
}

type Config struct {
	Listen   string // UDP host:port of the relay
	PublicIP string // the relay's public IP: targets on it are reached through loopback
	PortLo   int    // public ports for tunnelled servers
	PortHi   int
	DataDir  string // keeps which key owns which public port
	Limits   Limits
	Logf     func(string, ...any)
}

const (
	idle      = 3 * time.Minute  // a forwarding session without traffic ends
	tunnelTTL = 90 * time.Second // a tunnel without keepalive stops taking clients
	clientTTL = 5 * time.Minute  // a server may answer a client this long after it was heard
	nonceTTL  = 30 * time.Second
)

type bucket struct {
	tokens float64
	last   time.Time
}

func (b *bucket) take(n int, rate float64, now time.Time) bool {
	b.tokens += now.Sub(b.last).Seconds() * rate
	if b.tokens > rate {
		b.tokens = rate // one second of burst
	}
	b.last = now
	if b.tokens < float64(n) {
		return false
	}
	b.tokens -= float64(n)
	return true
}

type fwdKey struct{ client, target netip.AddrPort }

type fwd struct {
	key     fwdKey
	up      *net.UDPConn
	last    time.Time
	in, out bucket
}

type tunnel struct {
	fp      string
	port    int
	pub     *net.UDPConn
	server  netip.AddrPort // where the registered server is now
	keep    time.Time
	clients map[netip.AddrPort]time.Time
	in, out bucket
}

type Server struct {
	cfg    Config
	lim    Limits
	conn   *net.UDPConn
	public netip.Addr

	mu      sync.Mutex
	fwds    map[fwdKey]*fwd
	perIP   map[netip.Addr]int
	tunnels map[string]*tunnel // by fingerprint
	ports   map[string]int     // fingerprint -> public port, persisted
	nonces  map[netip.AddrPort]nonceEntry
	closed  bool
}

type nonceEntry struct {
	nonce [32]byte
	fp    string
	until time.Time
}

func Start(cfg Config) (*Server, error) {
	if cfg.Logf == nil {
		cfg.Logf = log.Printf
	}
	addr, err := net.ResolveUDPAddr("udp", cfg.Listen)
	if err != nil {
		return nil, err
	}
	conn, err := net.ListenUDP("udp", addr)
	if err != nil {
		return nil, err
	}
	s := &Server{cfg: cfg, lim: cfg.Limits.withDefaults(), conn: conn, fwds: map[fwdKey]*fwd{},
		perIP: map[netip.Addr]int{}, tunnels: map[string]*tunnel{}, ports: map[string]int{},
		nonces: map[netip.AddrPort]nonceEntry{}}
	if cfg.PublicIP != "" {
		if s.public, err = netip.ParseAddr(cfg.PublicIP); err != nil {
			conn.Close()
			return nil, err
		}
	}
	if cfg.DataDir != "" {
		if err := os.MkdirAll(cfg.DataDir, 0o700); err != nil {
			conn.Close()
			return nil, err
		}
		if b, err := os.ReadFile(filepath.Join(cfg.DataDir, "ports.json")); err == nil {
			json.Unmarshal(b, &s.ports)
		}
	}
	go s.read()
	go s.sweep()
	return s, nil
}

// Sessions reports forwarding sessions and registered tunnels now.
func (s *Server) Sessions() (forwards, tunnels int) {
	s.mu.Lock()
	defer s.mu.Unlock()
	return len(s.fwds), len(s.tunnels)
}

func (s *Server) Addr() *net.UDPAddr { return s.conn.LocalAddr().(*net.UDPAddr) }

func (s *Server) Close() {
	s.mu.Lock()
	s.closed = true
	for _, f := range s.fwds {
		f.up.Close()
	}
	for _, t := range s.tunnels {
		t.pub.Close()
	}
	s.mu.Unlock()
	s.conn.Close()
}

func (s *Server) deny(to netip.AddrPort, why string) {
	s.conn.WriteToUDPAddrPort(append(header(tDeny), why...), to)
}

func (s *Server) read() {
	buf := make([]byte, maxDatagram)
	for {
		n, from, err := s.conn.ReadFromUDPAddrPort(buf)
		if err != nil {
			return
		}
		from = netip.AddrPortFrom(from.Addr().Unmap(), from.Port())
		t, body, ok := parse(buf[:n])
		if !ok {
			continue
		}
		switch t {
		case tFwd:
			s.forward(from, body)
		case tHello:
			s.hello(from, string(body))
		case tProve:
			s.prove(from, body)
		case tTun:
			s.fromServer(from, body)
		case tKeep:
			s.keepalive(from)
		}
	}
}

// ---- forward: client -> chat server ----

func (s *Server) forward(client netip.AddrPort, body []byte) {
	target, ok := getAddr(body)
	if !ok {
		return
	}
	payload := body[addrLen:]
	now := time.Now()
	key := fwdKey{client, target}
	s.mu.Lock()
	f := s.fwds[key]
	if f == nil {
		var why string
		f, why = s.openLocked(key, now)
		if f == nil {
			s.mu.Unlock()
			if why != "" {
				s.deny(client, why)
			}
			return
		}
	}
	f.last = now
	ok = f.in.take(len(payload), float64(s.lim.BytesPerSec), now)
	s.mu.Unlock()
	if ok {
		f.up.Write(payload)
	}
}

// openLocked starts a forwarding session. Caller holds s.mu.
func (s *Server) openLocked(key fwdKey, now time.Time) (*fwd, string) {
	if s.closed {
		return nil, ""
	}
	dial := key.target
	switch {
	case s.public.IsValid() && key.target.Addr() == s.public:
		// A chat server or tunnel on this machine: reach it through loopback.
		dial = netip.AddrPortFrom(netip.MustParseAddr("127.0.0.1"), key.target.Port())
		if key.target.Port() == uint16(s.Addr().Port) {
			return nil, "the relay itself is not a target"
		}
	case !Public(key.target.Addr()):
		return nil, "target address not allowed"
	}
	if key.target.Port() < 1024 {
		return nil, "target port not allowed"
	}
	if s.perIP[key.client.Addr()] >= s.lim.ForwardsPerIP || len(s.fwds) >= s.lim.Forwards {
		return nil, "too many sessions"
	}
	up, err := net.DialUDP("udp", nil, net.UDPAddrFromAddrPort(dial))
	if err != nil {
		return nil, "cannot reach target"
	}
	rate := float64(s.lim.BytesPerSec)
	f := &fwd{key: key, up: up, last: now, in: bucket{tokens: rate, last: now}, out: bucket{tokens: rate, last: now}}
	s.fwds[key] = f
	s.perIP[key.client.Addr()]++
	go s.back(f)
	return f, ""
}

// back carries the chat server's replies to the client, with the server's address in front.
func (s *Server) back(f *fwd) {
	buf := make([]byte, maxDatagram)
	out := append(header(tFwd), make([]byte, 0, addrLen+maxDatagram)...)
	out = putAddr(out, f.key.target)
	for {
		n, err := f.up.Read(buf)
		if err != nil {
			return
		}
		now := time.Now()
		s.mu.Lock()
		ok := s.fwds[f.key] == f && f.out.take(n, float64(s.lim.BytesPerSec), now)
		if ok {
			f.last = now
		}
		s.mu.Unlock()
		if ok {
			s.conn.WriteToUDPAddrPort(append(out[:headerLen+addrLen], buf[:n]...), f.key.client)
		}
	}
}

// ---- tunnel: registering a chat server ----

func (s *Server) hello(from netip.AddrPort, fp string) {
	if len(fp) > 64 || fp == "" {
		return
	}
	var e nonceEntry
	rand.Read(e.nonce[:])
	e.fp, e.until = fp, time.Now().Add(nonceTTL)
	s.mu.Lock()
	if len(s.nonces) > 10000 {
		s.mu.Unlock()
		return
	}
	s.nonces[from] = e
	s.mu.Unlock()
	s.conn.WriteToUDPAddrPort(append(header(tNonce), e.nonce[:]...), from)
}

// ProofMessage is what a server signs to register: the context, the relay's nonce and its fingerprint.
func ProofMessage(nonce []byte, fp string) []byte {
	m := append([]byte{}, proveContext...)
	m = append(m, nonce...)
	return append(m, fp...)
}

func (s *Server) prove(from netip.AddrPort, body []byte) {
	if len(body) < 32+2 {
		return
	}
	nonce := body[:32]
	n := int(binary.BigEndian.Uint16(body[32:34]))
	if len(body) < 34+n {
		return
	}
	spki, sig := body[34:34+n], body[34+n:]
	s.mu.Lock()
	e, ok := s.nonces[from]
	delete(s.nonces, from)
	s.mu.Unlock()
	if !ok || time.Now().After(e.until) || [32]byte(nonce) != e.nonce {
		s.deny(from, "stale registration")
		return
	}
	pub, err := x509.ParsePKIXPublicKey(spki)
	key, isEC := pub.(*ecdsa.PublicKey)
	if err != nil || !isEC || wire.Fingerprint(spki) != e.fp {
		s.deny(from, "key does not match the fingerprint")
		return
	}
	digest := sha256.Sum256(ProofMessage(nonce, e.fp))
	if !ecdsa.VerifyASN1(key, digest[:], sig) {
		s.deny(from, "bad signature")
		return
	}
	port, why := s.bind(e.fp, from)
	if port == 0 {
		s.deny(from, why)
		return
	}
	s.conn.WriteToUDPAddrPort(binary.BigEndian.AppendUint16(header(tReady), uint16(port)), from)
}

// bind gives fp its public port (the same one as before, if it had one) and points it at server.
func (s *Server) bind(fp string, server netip.AddrPort) (int, string) {
	s.mu.Lock()
	defer s.mu.Unlock()
	now := time.Now()
	if t := s.tunnels[fp]; t != nil {
		t.server, t.keep = server, now
		return t.port, ""
	}
	behind := 0
	for _, t := range s.tunnels {
		if t.server.Addr() == server.Addr() && now.Sub(t.keep) < tunnelTTL {
			behind++
		}
	}
	if behind >= s.lim.TunnelsPerIP {
		return 0, "too many servers from this address"
	}
	port, known := s.ports[fp]
	if !known {
		if len(s.ports) >= s.lim.Tunnels {
			return 0, "the relay has no free ports"
		}
		taken := map[int]bool{}
		for _, p := range s.ports {
			taken[p] = true
		}
		for p := s.cfg.PortLo; p <= s.cfg.PortHi; p++ {
			if !taken[p] {
				port = p
				break
			}
		}
		if port == 0 {
			return 0, "the relay has no free ports"
		}
	}
	pub, err := net.ListenUDP("udp", &net.UDPAddr{Port: port})
	if err != nil {
		return 0, "cannot open the public port"
	}
	if !known {
		s.ports[fp] = port
		s.savePortsLocked()
	}
	rate := float64(s.lim.BytesPerSec) * 4 // a server talks to many clients
	t := &tunnel{fp: fp, port: port, pub: pub, server: server, keep: now, clients: map[netip.AddrPort]time.Time{},
		in: bucket{tokens: rate, last: now}, out: bucket{tokens: rate, last: now}}
	s.tunnels[fp] = t
	go s.toServer(t)
	return port, ""
}

func (s *Server) savePortsLocked() {
	if s.cfg.DataDir == "" {
		return
	}
	b, _ := json.Marshal(s.ports)
	tmp := filepath.Join(s.cfg.DataDir, "ports.json.tmp")
	if os.WriteFile(tmp, b, 0o600) == nil {
		os.Rename(tmp, filepath.Join(s.cfg.DataDir, "ports.json"))
	}
}

// toServer passes what clients send to the public port on to the registered server.
func (s *Server) toServer(t *tunnel) {
	buf := make([]byte, maxDatagram)
	for {
		n, client, err := t.pub.ReadFromUDPAddrPort(buf)
		if err != nil {
			return
		}
		client = netip.AddrPortFrom(client.Addr().Unmap(), client.Port())
		now := time.Now()
		s.mu.Lock()
		alive := now.Sub(t.keep) < tunnelTTL
		ok := alive && t.in.take(n, float64(s.lim.BytesPerSec)*4, now)
		if ok {
			if _, seen := t.clients[client]; seen || len(t.clients) < 4096 {
				t.clients[client] = now
			} else {
				ok = false
			}
		}
		server := t.server
		s.mu.Unlock()
		if !ok {
			continue
		}
		out := putAddr(header(tTun), client)
		s.conn.WriteToUDPAddrPort(append(out, buf[:n]...), server)
	}
}

// fromServer sends a registered server's datagram to one of its clients, only to clients it heard from.
func (s *Server) fromServer(from netip.AddrPort, body []byte) {
	client, ok := getAddr(body)
	if !ok {
		return
	}
	now := time.Now()
	s.mu.Lock()
	var t *tunnel
	for _, c := range s.tunnels {
		if c.server == from {
			t = c
			break
		}
	}
	ok = t != nil
	if ok {
		seen, known := t.clients[client]
		ok = known && now.Sub(seen) < clientTTL && t.out.take(len(body)-addrLen, float64(s.lim.BytesPerSec)*4, now)
	}
	s.mu.Unlock()
	if ok {
		t.pub.WriteToUDPAddrPort(body[addrLen:], client)
	}
}

func (s *Server) keepalive(from netip.AddrPort) {
	s.mu.Lock()
	found := false
	for _, t := range s.tunnels {
		if t.server == from {
			t.keep, found = time.Now(), true
		}
	}
	s.mu.Unlock()
	if found {
		s.conn.WriteToUDPAddrPort(header(tKeep), from)
	} else {
		s.deny(from, "not registered")
	}
}

// sweep ends idle forwarding sessions, forgets old nonces and closes tunnels gone quiet.
func (s *Server) sweep() {
	for {
		time.Sleep(15 * time.Second)
		now := time.Now()
		s.mu.Lock()
		if s.closed {
			s.mu.Unlock()
			return
		}
		for k, f := range s.fwds {
			if now.Sub(f.last) > idle {
				f.up.Close()
				delete(s.fwds, k)
				if s.perIP[k.client.Addr()]--; s.perIP[k.client.Addr()] <= 0 {
					delete(s.perIP, k.client.Addr())
				}
			}
		}
		for a, e := range s.nonces {
			if now.After(e.until) {
				delete(s.nonces, a)
			}
		}
		for fp, t := range s.tunnels {
			if now.Sub(t.keep) > 10*tunnelTTL {
				t.pub.Close()
				delete(s.tunnels, fp) // its port stays reserved for the key in s.ports
			} else {
				for c, seen := range t.clients {
					if now.Sub(seen) > clientTTL {
						delete(t.clients, c)
					}
				}
			}
		}
		s.mu.Unlock()
	}
}

var errClosed = errors.New("relay: closed")
