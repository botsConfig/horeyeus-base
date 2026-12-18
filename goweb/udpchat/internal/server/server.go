// Package server ships the app and relays opaque messages.
package server

import (
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/sha256"
	"crypto/tls"
	"crypto/x509"
	"crypto/x509/pkix"
	"encoding/json"
	"encoding/pem"
	"errors"
	"fmt"
	"io"
	"log"
	"math/big"
	"net"
	"os"
	"path/filepath"
	"slices"
	"sync"
	"time"

	"github.com/quic-go/quic-go"

	"horeyeus/udpchat/internal/chat"
	"horeyeus/udpchat/internal/e2e"
	"horeyeus/udpchat/internal/wire"
)

const (
	MaxClients = 1000

	maxNames       = 10000
	maxRooms       = 1000
	maxMembers     = 100000 // over all rooms
	maxQueueMsgs   = 500
	maxQueueBytes  = 4 << 20
	maxQueuedTotal = 256 << 20
	maxOutBytes    = 16 << 20 // unsent bytes per connection before it is dropped
	chunkUsers     = 200
)

// Limits caps one server; zero fields take the defaults above. A host running many servers in one
// process (driftd) sets them lower.
type Limits struct {
	Clients     int // connected at once
	Names       int // registered usernames
	QueueBytes  int // waiting for one offline user
	QueuedTotal int // waiting for all offline users
}

func (l Limits) withDefaults() Limits {
	if l.Clients <= 0 {
		l.Clients = MaxClients
	}
	if l.Names <= 0 {
		l.Names = maxNames
	}
	if l.QueueBytes <= 0 {
		l.QueueBytes = maxQueueBytes
	}
	if l.QueuedTotal <= 0 {
		l.QueuedTotal = maxQueuedTotal
	}
	return l
}

type Config struct {
	Listen  string
	AppPath string
	// App, if set, is used instead of reading AppPath, so many servers can share one copy.
	App     []byte
	DataDir string
	Limits  Limits
	// PublicHost, if set, is the host written in the URL (listening on 0.0.0.0, say, behind a public IP).
	PublicHost string
	// PacketConn, if set, carries QUIC instead of a socket on Listen (a relay tunnel), and PublicPort is
	// the port written in the URL then.
	PacketConn net.PacketConn
	PublicPort int
	// Tap, if set, sees every frame body the server receives and sends,
	// except the app itself. For tests.
	Tap func([]byte)
}

type queued struct {
	seq uint64
	raw []byte
}

type user struct {
	pub    []byte
	conn   *conn
	queue  []queued
	qbytes int
}

type outFrame struct {
	typ   byte
	parts [][]byte
}

type conn struct {
	q    *quic.Conn
	wake chan struct{}

	mu       sync.Mutex
	out      []outFrame
	outBytes int

	// guarded by Server.mu
	name      string
	challenge *e2e.Challenge
	claimName string
	claimPub  []byte

	sentApp bool // read loop only

	media  bucket // call datagrams this connection may still send, see call.go
	signal bucket // guarded by Server.mu
}

type Server struct {
	URL string

	app     []byte
	appHash [32]byte
	names   string // file persisting name -> public key
	tap     func([]byte)
	lim     Limits

	tr     *quic.Transport
	udp    net.PacketConn
	ln     *quic.Listener
	ctx    context.Context
	cancel context.CancelFunc

	mu     sync.Mutex
	users  map[string]*user
	rooms  map[string]map[string]bool
	conns  map[*conn]bool
	seq    uint64
	queued int
	joins  int // room memberships
}

// LoadIdentity returns the server key in dir (made on first use) and its fingerprint, as in the URL.
func LoadIdentity(dir string) (*ecdsa.PrivateKey, string, error) {
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return nil, "", err
	}
	key, err := loadKey(dir)
	if err != nil {
		return nil, "", err
	}
	_, fp, err := selfSigned(key)
	return key, fp, err
}

func loadKey(dir string) (*ecdsa.PrivateKey, error) {
	path := filepath.Join(dir, "key.pem")
	b, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		k, err := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
		if err != nil {
			return nil, err
		}
		der, err := x509.MarshalPKCS8PrivateKey(k)
		if err != nil {
			return nil, err
		}
		f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
		if err != nil {
			return nil, err
		}
		err = pem.Encode(f, &pem.Block{Type: "PRIVATE KEY", Bytes: der})
		if cerr := f.Close(); err == nil {
			err = cerr
		}
		return k, err
	}
	if err != nil {
		return nil, err
	}
	p, _ := pem.Decode(b)
	if p == nil {
		return nil, fmt.Errorf("%s: not a PEM key", path)
	}
	k, err := x509.ParsePKCS8PrivateKey(p.Bytes)
	if err != nil {
		return nil, fmt.Errorf("%s: %w", path, err)
	}
	ek, ok := k.(*ecdsa.PrivateKey)
	if !ok {
		return nil, fmt.Errorf("%s: unexpected key type", path)
	}
	return ek, os.Chmod(path, 0o600)
}

func selfSigned(k *ecdsa.PrivateKey) (tls.Certificate, string, error) {
	t := &x509.Certificate{
		SerialNumber: big.NewInt(1),
		Subject:      pkix.Name{CommonName: "goudp"},
		NotBefore:    time.Now().Add(-time.Hour),
		NotAfter:     time.Now().AddDate(10, 0, 0),
		KeyUsage:     x509.KeyUsageDigitalSignature,
		ExtKeyUsage:  []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth},
	}
	der, err := x509.CreateCertificate(rand.Reader, t, t, &k.PublicKey, k)
	if err != nil {
		return tls.Certificate{}, "", err
	}
	spki, err := x509.MarshalPKIXPublicKey(&k.PublicKey)
	if err != nil {
		return tls.Certificate{}, "", err
	}
	return tls.Certificate{Certificate: [][]byte{der}, PrivateKey: k}, wire.Fingerprint(spki), nil
}

// Start listens and serves in the background until Close.
// LoadApp reads a chat app for Config.App.
func LoadApp(path string) ([]byte, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	return io.ReadAll(io.LimitReader(f, wire.MaxApp+1))
}

func Start(cfg Config) (*Server, error) {
	app := cfg.App
	if app == nil {
		var err error
		if app, err = LoadApp(cfg.AppPath); err != nil {
			return nil, err
		}
	}
	if len(app) > wire.MaxApp {
		return nil, errors.New("app is larger than 64 MiB")
	}
	if err := os.MkdirAll(cfg.DataDir, 0o700); err != nil {
		return nil, err
	}
	key, err := loadKey(cfg.DataDir)
	if err != nil {
		return nil, err
	}
	cert, fp, err := selfSigned(key)
	if err != nil {
		return nil, err
	}
	s := &Server{
		app: app, appHash: sha256.Sum256(app),
		names: filepath.Join(cfg.DataDir, "names.json"), tap: cfg.Tap, lim: cfg.Limits.withDefaults(),
		users: map[string]*user{}, rooms: map[string]map[string]bool{}, conns: map[*conn]bool{},
		// Start high so that sequence numbers do not repeat after a restart.
		seq: uint64(time.Now().UnixNano()),
	}
	if err := s.loadNames(); err != nil {
		return nil, err
	}

	qc := &quic.Config{KeepAlivePeriod: wire.KeepAlive, MaxIdleTimeout: wire.IdleTimeout, MaxIncomingStreams: 1, MaxIncomingUniStreams: -1,
		EnableDatagrams: true} // datagrams carry call media, see call.go
	if cfg.PacketConn != nil {
		s.udp = cfg.PacketConn
		qc.InitialPacketSize, qc.DisablePathMTUDiscovery = wire.RelayPacketSize, true // room for the relay header
	} else {
		addr, err := net.ResolveUDPAddr("udp", cfg.Listen)
		if err != nil {
			return nil, err
		}
		if s.udp, err = net.ListenUDP("udp", addr); err != nil {
			return nil, err
		}
	}
	s.tr = &quic.Transport{Conn: s.udp}
	s.ln, err = s.tr.Listen(
		&tls.Config{Certificates: []tls.Certificate{cert}, MinVersion: tls.VersionTLS13, NextProtos: []string{wire.ALPN}},
		qc,
	)
	if err != nil {
		s.udp.Close()
		return nil, err
	}
	host, _, err := net.SplitHostPort(cfg.Listen)
	if err != nil && cfg.PacketConn == nil {
		s.udp.Close()
		return nil, err
	}
	if cfg.PublicHost != "" {
		host = cfg.PublicHost
	}
	if host == "" {
		host = "127.0.0.1"
	}
	port := cfg.PublicPort
	if port == 0 {
		port = s.udp.LocalAddr().(*net.UDPAddr).Port
	}
	s.URL = "goudp://" + net.JoinHostPort(host, fmt.Sprint(port)) + "/" + fp
	s.ctx, s.cancel = context.WithCancel(context.Background())
	go s.accept()
	return s, nil
}

// Clients is how many clients are connected now.
func (s *Server) Clients() int {
	s.mu.Lock()
	defer s.mu.Unlock()
	return len(s.conns)
}

func (s *Server) Close() {
	s.cancel()
	s.ln.Close()
	s.mu.Lock()
	for c := range s.conns {
		c.q.CloseWithError(0, "server shutting down")
	}
	s.mu.Unlock()
	s.tr.Close()
	s.udp.Close()
}

func (s *Server) loadNames() error {
	b, err := os.ReadFile(s.names)
	if errors.Is(err, os.ErrNotExist) {
		return nil
	}
	if err != nil {
		return err
	}
	var m map[string][]byte
	if err := json.Unmarshal(b, &m); err != nil {
		return fmt.Errorf("%s: %w", s.names, err)
	}
	for name, pub := range m {
		s.users[name] = &user{pub: pub}
	}
	return nil
}

// saveNames must be called with s.mu held.
func (s *Server) saveNames() error {
	m := make(map[string][]byte, len(s.users))
	for name, u := range s.users {
		m[name] = u.pub
	}
	b, err := json.Marshal(m)
	if err != nil {
		return err
	}
	if err := os.WriteFile(s.names+".tmp", b, 0o600); err != nil {
		return err
	}
	return os.Rename(s.names+".tmp", s.names)
}

func (s *Server) accept() {
	for {
		q, err := s.ln.Accept(s.ctx)
		if err != nil {
			return
		}
		c := &conn{q: q, wake: make(chan struct{}, 1)}
		s.mu.Lock()
		full := len(s.conns) >= s.lim.Clients
		if !full {
			s.conns[c] = true
		}
		s.mu.Unlock()
		if full {
			q.CloseWithError(1, "server full")
			continue
		}
		go s.serve(c)
	}
}

func (s *Server) serve(c *conn) {
	defer s.drop(c)
	ctx, cancel := context.WithTimeout(s.ctx, 10*time.Second)
	st, err := c.q.AcceptStream(ctx)
	cancel()
	if err != nil {
		return
	}
	go c.write(st)
	go s.datagrams(c)
	st.SetReadDeadline(time.Now().Add(10 * time.Second))
	for first := true; ; first = false {
		typ, b, err := wire.ReadFrame(st, wire.MaxMessage)
		if err != nil {
			return
		}
		if first {
			st.SetReadDeadline(time.Time{})
		}
		if s.tap != nil {
			s.tap(b)
		}
		switch typ {
		case wire.TypeHello:
		case wire.TypeGetApp:
			if c.sentApp {
				return
			}
			c.sentApp = true
			c.push(outFrame{wire.TypeApp, [][]byte{s.appHash[:], s.app}}, 0)
		case wire.TypeMsg:
			var m chat.Msg
			if json.Unmarshal(b, &m) != nil {
				return
			}
			s.handle(c, m)
		default:
			return
		}
	}
}

func (s *Server) drop(c *conn) {
	c.q.CloseWithError(0, "")
	s.mu.Lock()
	defer s.mu.Unlock()
	delete(s.conns, c)
	if u := s.users[c.name]; u != nil && u.conn == c {
		u.conn = nil
		s.presence(c.name)
	}
}

// push never blocks; a connection that does not keep up is dropped. Messages
// stay in the user's queue until acknowledged.
func (c *conn) push(f outFrame, size int) {
	c.mu.Lock()
	c.out = append(c.out, f)
	c.outBytes += size
	over := c.outBytes > maxOutBytes
	c.mu.Unlock()
	if over {
		c.q.CloseWithError(2, "too slow")
	}
	select {
	case c.wake <- struct{}{}:
	default:
	}
}

func (c *conn) write(st *quic.Stream) {
	for {
		c.mu.Lock()
		out := c.out
		c.out, c.outBytes = nil, 0
		c.mu.Unlock()
		for _, f := range out {
			if wire.WriteFrame(st, f.typ, f.parts...) != nil {
				c.q.CloseWithError(0, "")
				return
			}
		}
		select {
		case <-c.wake:
		case <-c.q.Context().Done():
			return
		}
	}
}

func (s *Server) sendRaw(c *conn, raw []byte) {
	if s.tap != nil {
		s.tap(raw)
	}
	c.push(outFrame{wire.TypeMsg, [][]byte{raw}}, len(raw))
}

func (s *Server) sendMsg(c *conn, m chat.Msg) {
	raw, err := json.Marshal(m)
	if err != nil {
		log.Print(err)
		return
	}
	s.sendRaw(c, raw)
}

func fail(code, text string) chat.Msg { return chat.Msg{T: "error", Code: code, Text: text} }

// broadcast and the helpers below must be called with s.mu held.
func (s *Server) broadcast(m chat.Msg) {
	for _, u := range s.users {
		if u.conn != nil {
			s.sendMsg(u.conn, m)
		}
	}
}

func (s *Server) info(name string) chat.UserInfo {
	u := s.users[name]
	return chat.UserInfo{Name: name, Pub: u.pub, Online: u.conn != nil}
}

func (s *Server) presence(name string) {
	s.broadcast(chat.Msg{T: "users", Users: []chat.UserInfo{s.info(name)}})
}

func (s *Server) roomMsg(room string) chat.Msg {
	var members []string
	for name := range s.rooms[room] {
		members = append(members, name)
	}
	slices.Sort(members)
	return chat.Msg{T: "room", Room: room, Members: members}
}

func (s *Server) handle(c *conn, m chat.Msg) {
	s.mu.Lock()
	defer s.mu.Unlock()
	switch m.T {
	case "hello":
		s.hello(c, m)
		return
	case "auth":
		s.auth(c, m)
		return
	}
	me := s.users[c.name]
	if me == nil || me.conn != c {
		e := fail("auth", "not logged in")
		e.ID, e.To = m.ID, m.To
		s.sendMsg(c, e)
		return
	}
	switch m.T {
	case "signal":
		s.forwardSignal(c, m)
	case "join":
		if !chat.ValidName(m.Room) {
			return
		}
		r := s.rooms[m.Room]
		if !r[c.name] {
			if s.joins >= maxMembers || r == nil && len(s.rooms) >= maxRooms {
				s.sendMsg(c, fail("full", "too many rooms"))
				return
			}
			if r == nil {
				r = map[string]bool{}
				s.rooms[m.Room] = r
			}
			r[c.name] = true
			s.joins++
		}
		s.broadcast(s.roomMsg(m.Room))
	case "send":
		s.relay(c, m)
	case "got":
		i := slices.IndexFunc(me.queue, func(q queued) bool { return q.seq == m.Seq })
		if i >= 0 {
			n := len(me.queue[i].raw)
			me.qbytes -= n
			s.queued -= n
			me.queue = slices.Delete(me.queue, i, i+1)
		}
	}
}

func (s *Server) hello(c *conn, m chat.Msg) {
	if c.name != "" && s.users[c.name] != nil && s.users[c.name].conn == c {
		return
	}
	if m.Name != "" && !chat.ValidName(m.Name) || len(m.Pub) != 32 {
		s.sendMsg(c, fail("taken", "invalid username"))
		return
	}
	// A repeated hello gets the same challenge, so either answer is valid.
	if c.challenge == nil || c.claimName != m.Name || !slices.Equal(c.claimPub, m.Pub) {
		ch, err := e2e.NewChallenge()
		if err != nil {
			log.Print(err)
			return
		}
		c.challenge, c.claimName, c.claimPub = ch, m.Name, m.Pub
	}
	s.sendMsg(c, chat.Msg{T: "challenge", Eph: c.challenge.Eph, Nonce: c.challenge.Nonce})
}

// auth logs the connection in once it has proven that it holds the private key
// of the identity it claims. One identity has exactly one username.
func (s *Server) auth(c *conn, m chat.Msg) {
	if c.challenge == nil || !c.challenge.Verify(c.claimPub, c.claimName, m.Mac) {
		return
	}
	name, pub := c.claimName, c.claimPub
	c.challenge = nil
	bound := ""
	for n, u := range s.users {
		if slices.Equal(u.pub, pub) {
			bound = n
			break
		}
	}
	switch {
	case bound != "":
		name = bound
	case name == "":
		s.sendMsg(c, fail("noname", "pick a username"))
		return
	case s.users[name] != nil:
		s.sendMsg(c, fail("taken", "that username is taken"))
		return
	case len(s.users) >= s.lim.Names:
		s.sendMsg(c, fail("taken", "the server accepts no more users"))
		return
	default:
		s.users[name] = &user{pub: pub}
		if err := s.saveNames(); err != nil {
			log.Print(err)
			delete(s.users, name)
			s.sendMsg(c, fail("taken", "the server could not save the username"))
			return
		}
	}
	u := s.users[name]
	if old := u.conn; old != nil && old != c {
		s.sendMsg(old, fail("replaced", "signed in from another window"))
		old.name = ""
	}
	u.conn, c.name = c, name
	s.sendMsg(c, chat.Msg{T: "welcome", Name: name, Caps: []string{CapCall}})
	var all []chat.UserInfo
	for n := range s.users {
		all = append(all, s.info(n))
	}
	for part := range slices.Chunk(all, chunkUsers) {
		s.sendMsg(c, chat.Msg{T: "users", Users: part})
	}
	for room := range s.rooms {
		s.sendMsg(c, s.roomMsg(room))
	}
	s.presence(name)
	for _, q := range u.queue {
		s.sendRaw(c, q.raw)
	}
}

func (s *Server) relay(c *conn, m chat.Msg) {
	reject := func(text string) {
		e := fail("send", text)
		e.ID, e.To = m.ID, m.To
		s.sendMsg(c, e)
	}
	to := s.users[m.To]
	switch {
	case to == nil || m.To == c.name:
		reject("unknown recipient")
		return
	case len(m.ID) > chat.MaxID || len(m.Box) == 0 || len(m.Box) > chat.MaxBox:
		reject("message too large")
		return
	case m.Room != "" && (!s.rooms[m.Room][c.name] || !s.rooms[m.Room][m.To]):
		reject("not a member of that room")
		return
	}
	s.seq++
	raw, err := json.Marshal(chat.Msg{T: "msg", Seq: s.seq, ID: m.ID, From: c.name, To: m.To, Room: m.Room, Box: m.Box})
	if err != nil || len(raw) > wire.MaxMessage {
		reject("message too large")
		return
	}
	if len(to.queue) >= maxQueueMsgs || to.qbytes+len(raw) > s.lim.QueueBytes || s.queued+len(raw) > s.lim.QueuedTotal {
		reject(m.To + " has too many waiting messages")
		return
	}
	to.queue = append(to.queue, queued{s.seq, raw})
	to.qbytes += len(raw)
	s.queued += len(raw)
	if to.conn != nil {
		s.sendRaw(to.conn, raw)
	}
	s.sendMsg(c, chat.Msg{T: "ack", ID: m.ID, To: m.To})
}
