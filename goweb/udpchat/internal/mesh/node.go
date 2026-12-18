package mesh

import (
	"context"
	"crypto/ed25519"
	"crypto/rand"
	"crypto/tls"
	"crypto/x509"
	"encoding/binary"
	"errors"
	"fmt"
	"net"
	"net/netip"
	"slices"
	"sort"
	"strconv"
	"sync"
	"time"

	"github.com/quic-go/quic-go"
)

const (
	ALPN        = "dlmesh/1"
	K           = 8 // records stored at the K closest nodes
	maxTable    = 1024
	maxRelayFor = 8
	republish   = 30 * time.Minute
	mailPoll    = 2 * time.Minute
	rpcTimeout  = 6 * time.Second
	dialTimeout = 4 * time.Second
	LANPort     = 47474
)

// Datagram prefixes (QUIC datagrams between nodes).
const (
	dgDirect  = 0x01 // payload for the peer itself
	dgViaRel  = 0x02 // to relay: 32-byte destination ID, payload
	dgFromRel = 0x03 // from relay: 32-byte source ID, payload
)

type Config struct {
	Seed      []byte
	Name      string
	Listen    string // UDP address, ":0" for any port
	DataDir   string // mailbox for others; "" keeps it in memory
	Relay     bool   // relay for unreachable peers when reachable ourselves
	Bootstrap []string
	LAN       bool // find peers on the local network
	NAT       bool // ask the router to open our port (UPnP / NAT-PMP)
	// PublicAddrs are extra addresses to announce (tests, port forwards set by hand).
	PublicAddrs []string
	// NoDialback makes the node assume it is unreachable; NoAddrs announces no address at all,
	// like a phone behind carrier NAT (tests).
	NoDialback, NoAddrs bool

	OnMessage  func(from ID, kind string, box []byte)
	OnDatagram func(from ID, payload []byte)
	OnState    func(s State)
	Logf       func(format string, args ...any)
}

// State is what the app shows about the node.
type State struct {
	ID        ID
	Peers     int
	Reachable bool
	Addrs     []string
	Relays    []ID
	Mode      string // "direct", "relayed", "offline"
}

type Node struct {
	cfg  Config
	ID   *Identity
	udp  *net.UDPConn
	tr   *quic.Transport
	ln   *quic.Listener
	ctx  context.Context
	stop context.CancelFunc
	mail *mailbox

	mu        sync.Mutex
	conns     map[ID]*quic.Conn
	table     map[ID]*Record
	seen      map[string]int // our address as peers report it -> how many
	natAddr   string
	reachable bool
	relays    []ID // relays serving us while unreachable
	relayFor  map[ID]bool
	seq       uint64
	dialing   map[ID]chan struct{}
	onMsg     func(from ID, kind string, box []byte)
	onDG      func(from ID, payload []byte)
}

// SetHandlers replaces the message and datagram handlers.
func (n *Node) SetHandlers(onMsg func(ID, string, []byte), onDG func(ID, []byte)) {
	n.mu.Lock()
	n.onMsg, n.onDG = onMsg, onDG
	n.mu.Unlock()
}

func (n *Node) message(from ID, kind string, box []byte) {
	n.mu.Lock()
	f := n.onMsg
	n.mu.Unlock()
	if f != nil {
		f(from, kind, box)
	}
}

func (n *Node) datagram(from ID, p []byte) {
	n.mu.Lock()
	f := n.onDG
	n.mu.Unlock()
	if f != nil {
		f(from, p)
	}
}

func (n *Node) logf(f string, a ...any) {
	if n.cfg.Logf != nil {
		n.cfg.Logf(f, a...)
	}
}

func Start(cfg Config) (*Node, error) {
	id, err := NewIdentity(cfg.Seed)
	if err != nil {
		return nil, err
	}
	if cfg.Listen == "" {
		cfg.Listen = ":0"
	}
	ua, err := net.ResolveUDPAddr("udp", cfg.Listen)
	if err != nil {
		return nil, err
	}
	udp, err := net.ListenUDP("udp", ua)
	if err != nil {
		return nil, err
	}
	_ = udp.SetReadBuffer(4 << 20)
	n := &Node{cfg: cfg, ID: id, udp: udp, tr: &quic.Transport{Conn: udp},
		conns: map[ID]*quic.Conn{}, table: map[ID]*Record{}, seen: map[string]int{},
		relayFor: map[ID]bool{}, dialing: map[ID]chan struct{}{}, seq: uint64(time.Now().Unix()),
		onMsg: cfg.OnMessage, onDG: cfg.OnDatagram}
	n.ctx, n.stop = context.WithCancel(context.Background())
	if n.mail, err = openMailbox(cfg.DataDir); err != nil {
		udp.Close()
		return nil, err
	}
	n.ln, err = n.tr.Listen(n.serverTLS(), quicConfig())
	if err != nil {
		udp.Close()
		return nil, err
	}
	go n.accept()
	go n.background()
	return n, nil
}

func (n *Node) Close() {
	n.stop()
	n.mu.Lock()
	for _, c := range n.conns {
		c.CloseWithError(0, "bye")
	}
	n.mu.Unlock()
	n.ln.Close()
	n.tr.Close()
	n.udp.Close()
	n.mail.save()
}

// SetPublicAddrs sets extra addresses to announce (a port forwarded by hand), then republishes.
func (n *Node) SetPublicAddrs(addrs []string) {
	n.mu.Lock()
	n.cfg.PublicAddrs = slices.Clone(addrs)
	n.mu.Unlock()
}

// Port is the local UDP port.
func (n *Node) Port() int { return n.udp.LocalAddr().(*net.UDPAddr).Port }

func quicConfig() *quic.Config {
	return &quic.Config{KeepAlivePeriod: 15 * time.Second, MaxIdleTimeout: 60 * time.Second,
		EnableDatagrams: true, MaxIncomingStreams: 256, HandshakeIdleTimeout: dialTimeout}
}

func (n *Node) serverTLS() *tls.Config {
	return &tls.Config{
		MinVersion: tls.VersionTLS13, NextProtos: []string{ALPN},
		Certificates: []tls.Certificate{n.ID.cert}, ClientAuth: tls.RequireAnyClientCert,
		VerifyPeerCertificate: func(raw [][]byte, _ [][]*x509.Certificate) error { _, err := peerID(raw); return err },
	}
}

// clientTLS accepts only `want`, or any valid node when want is nil.
func (n *Node) clientTLS(want *ID) *tls.Config {
	return &tls.Config{
		MinVersion: tls.VersionTLS13, NextProtos: []string{ALPN}, ServerName: "dlmesh",
		Certificates: []tls.Certificate{n.ID.cert}, InsecureSkipVerify: true, // the node ID is the check
		VerifyPeerCertificate: func(raw [][]byte, _ [][]*x509.Certificate) error {
			got, err := peerID(raw)
			if err == nil && want != nil && got != *want {
				err = errors.New("peer is not the node we asked for")
			}
			return err
		},
	}
}

func remoteID(c *quic.Conn) ID {
	id, _ := peerID(rawCerts(c.ConnectionState().TLS.PeerCertificates))
	return id
}

// --- connections ---

func (n *Node) accept() {
	for {
		c, err := n.ln.Accept(n.ctx)
		if err != nil {
			return
		}
		go n.adopt(c)
	}
}

// adopt keeps a connection (either direction) and serves the peer's requests on it.
func (n *Node) adopt(c *quic.Conn) {
	pid := remoteID(c)
	if pid == n.ID.ID {
		c.CloseWithError(0, "self")
		return
	}
	n.mu.Lock()
	// Both sides may dial at once (hole punching): keep a live connection, serve the other too.
	if old := n.conns[pid]; old == nil || old.Context().Err() != nil {
		n.conns[pid] = c
	}
	n.mu.Unlock()
	n.state()
	go n.datagrams(c, pid)
	for {
		st, err := c.AcceptStream(n.ctx)
		if err != nil {
			break
		}
		go n.serveStream(c, pid, st)
	}
	n.mu.Lock()
	if n.conns[pid] == c {
		delete(n.conns, pid)
	}
	delete(n.relayFor, pid)
	if i := slices.Index(n.relays, pid); i >= 0 {
		n.relays = slices.Delete(n.relays, i, i+1)
	}
	n.mu.Unlock()
	n.state()
}

func (n *Node) conn(id ID) *quic.Conn {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.conns[id]
}

// dialAddr connects to addr; want, if set, is the only node accepted there.
func (n *Node) dialAddr(addr string, want *ID) (*quic.Conn, error) {
	ua, err := net.ResolveUDPAddr("udp", addr)
	if err != nil {
		return nil, err
	}
	ctx, cancel := context.WithTimeout(n.ctx, dialTimeout)
	defer cancel()
	c, err := n.tr.Dial(ctx, ua, n.clientTLS(want), quicConfig())
	if err != nil {
		return nil, err
	}
	go n.adopt(c)
	if _, err := n.hello(c); err != nil {
		return nil, err
	}
	return c, nil
}

// Connect makes sure there is a connection to id, trying the record's addresses at once.
func (n *Node) Connect(id ID) (*quic.Conn, error) {
	if c := n.conn(id); c != nil {
		return c, nil
	}
	r := n.Resolve(id)
	if r == nil {
		return nil, errors.New("no record for " + id.Short())
	}
	return n.dialRecord(r)
}

func (n *Node) dialRecord(r *Record) (*quic.Conn, error) {
	if c := n.conn(r.ID); c != nil {
		return c, nil
	}
	if len(r.Addrs) == 0 {
		return nil, errors.New("no address")
	}
	type res struct {
		c   *quic.Conn
		err error
	}
	ch := make(chan res, len(r.Addrs))
	for _, a := range r.Addrs {
		go func(a string) { c, err := n.dialAddr(a, &r.ID); ch <- res{c, err} }(a)
	}
	var last error
	for range r.Addrs {
		x := <-ch
		if x.err == nil {
			return x.c, nil
		}
		last = x.err
	}
	return nil, last
}

// --- RPC ---

func (n *Node) call(c *quic.Conn, m *Msg) (*Msg, error) {
	ctx, cancel := context.WithTimeout(n.ctx, rpcTimeout)
	defer cancel()
	st, err := c.OpenStreamSync(ctx)
	if err != nil {
		return nil, err
	}
	st.SetDeadline(time.Now().Add(rpcTimeout))
	if err := writeMsg(st, m); err != nil {
		st.CancelRead(0)
		return nil, err
	}
	st.Close()
	r, err := readMsg(st)
	if err != nil {
		return nil, err
	}
	if r.Err != "" {
		return r, errors.New(r.Err)
	}
	return r, nil
}

func (n *Node) serveStream(c *quic.Conn, pid ID, st *quic.Stream) {
	defer st.Close()
	st.SetDeadline(time.Now().Add(rpcTimeout + 4*time.Second)) // relay calls wait for the next hop
	m, err := readMsg(st)
	if err != nil {
		st.CancelRead(0)
		return
	}
	reply := n.handle(c, pid, m)
	if reply == nil {
		reply = &Msg{Op: m.Op}
	}
	writeMsg(st, reply)
}

func fail(op, text string) *Msg { return &Msg{Op: op, Err: text} }

func (n *Node) handle(c *quic.Conn, pid ID, m *Msg) *Msg {
	now := time.Now()
	switch m.Op {
	case "hello":
		if m.Record != nil && m.Record.ID == pid {
			n.learn(m.Record, now)
		}
		self := n.Self()
		return &Msg{Op: "hello", Record: &self, Seen: c.RemoteAddr().String()}
	case "find":
		if m.Target == nil {
			return fail("find", "no target")
		}
		return &Msg{Op: "find", Records: n.closest(*m.Target, K, true)}
	case "store":
		if m.Record == nil {
			return fail("store", "no record")
		}
		if err := n.learn(m.Record, now); err != nil {
			return fail("store", err.Error())
		}
		return &Msg{Op: "store"}
	case "get":
		if m.Target == nil {
			return fail("get", "no target")
		}
		if *m.Target == n.ID.ID {
			self := n.Self()
			return &Msg{Op: "get", Record: &self}
		}
		n.mu.Lock()
		r := n.table[*m.Target]
		n.mu.Unlock()
		if r == nil || r.Expires < now.Unix() {
			return &Msg{Op: "get", Records: n.closest(*m.Target, K, true)}
		}
		rc := *r
		return &Msg{Op: "get", Record: &rc}
	case "deliver":
		from := pid
		if m.From != nil && *m.From != pid && n.isRelayOf(pid) { // relayed: the relay vouches for the sender's conn
			from = *m.From
		}
		if len(m.Box) > 0 {
			n.message(from, m.Kind, m.Box)
		}
		return &Msg{Op: "deliver"}
	case "mail_put":
		if m.To == nil || len(m.Box) == 0 {
			return fail("mail_put", "bad mail")
		}
		if err := n.mail.put(*m.To, Mail{From: pid, Kind: m.Kind, Box: m.Box, TS: now.Unix()}); err != nil {
			return fail("mail_put", err.Error())
		}
		return &Msg{Op: "mail_put"}
	case "mail_get":
		if m.Record == nil || m.Record.ID != pid || m.Record.Valid(now) != nil ||
			!ed25519.Verify(m.Record.SignPub, mailProof(pid, m.TS), m.Sig) || abs(now.Unix()-m.TS) > 300 {
			return fail("mail_get", "not the owner")
		}
		return &Msg{Op: "mail_get", Items: n.mail.take(pid)}
	case "relay":
		if m.To == nil || m.Inner == nil || m.Inner.Op != "deliver" {
			return fail("relay", "bad relay request")
		}
		if !n.cfg.Relay || !n.isReachable() {
			return fail("relay", "not a relay")
		}
		dst := n.conn(*m.To)
		if dst == nil {
			return fail("relay", "not connected to that node")
		}
		inner := *m.Inner
		inner.From = &pid // the authenticated sender, whatever the request said
		r, err := n.call(dst, &inner)
		if err != nil {
			return fail("relay", err.Error())
		}
		return r
	case "relay_me":
		// An unreachable node asks us to relay for it: it keeps this connection open.
		if !n.cfg.Relay || !n.isReachable() {
			return fail("relay_me", "not a relay")
		}
		n.mu.Lock()
		defer n.mu.Unlock()
		if len(n.relayFor) >= maxRelayFor && !n.relayFor[pid] {
			return fail("relay_me", "relay full")
		}
		n.relayFor[pid] = true
		return &Msg{Op: "relay_me"}
	case "punch":
		// pid wants to reach m.To, which is connected here: tell it to send packets to pid's address.
		if m.To == nil {
			return fail("punch", "no target")
		}
		dst := n.conn(*m.To)
		if dst == nil {
			return fail("punch", "not connected to that node")
		}
		go n.call(dst, &Msg{Op: "punch_now", From: &pid, Addr: c.RemoteAddr().String()})
		return &Msg{Op: "punch", Addr: dst.RemoteAddr().String()}
	case "punch_now":
		if m.From != nil && m.Addr != "" {
			want := *m.From
			go n.dialAddr(m.Addr, &want) // opens our NAT towards them; their dial meets it
		}
		return &Msg{Op: "punch_now"}
	case "dialback":
		// Can a fresh socket reach the caller's address? Tells it whether it is reachable.
		addr := c.RemoteAddr().String()
		return &Msg{Op: "dialback", Err: n.probe(addr, pid)}
	}
	return fail(m.Op, "unknown op")
}

func abs(v int64) int64 {
	if v < 0 {
		return -v
	}
	return v
}

func mailProof(id ID, ts int64) []byte {
	return []byte("dlmesh mail_get\n" + id.String() + "\n" + strconv.FormatInt(ts, 10))
}

func (n *Node) isRelayOf(pid ID) bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	return slices.Contains(n.relays, pid)
}

// probe dials addr from a new socket: unsolicited traffic only arrives if the node is reachable.
func (n *Node) probe(addr string, want ID) string {
	pc, err := net.ListenUDP("udp", nil)
	if err != nil {
		return err.Error()
	}
	tr := &quic.Transport{Conn: pc}
	defer func() { tr.Close(); pc.Close() }()
	ua, err := net.ResolveUDPAddr("udp", addr)
	if err != nil {
		return err.Error()
	}
	ctx, cancel := context.WithTimeout(n.ctx, 3*time.Second)
	defer cancel()
	c, err := tr.Dial(ctx, ua, n.clientTLS(&want), quicConfig())
	if err != nil {
		return "unreachable"
	}
	c.CloseWithError(0, "probe")
	return ""
}

// --- directory ---

func (n *Node) hello(c *quic.Conn) (*Msg, error) {
	self := n.Self()
	r, err := n.call(c, &Msg{Op: "hello", Record: &self})
	if err != nil {
		return nil, err
	}
	if r.Record != nil {
		n.learn(r.Record, time.Now())
	}
	if r.Seen != "" {
		n.mu.Lock()
		n.seen[r.Seen]++
		n.mu.Unlock()
	}
	return r, nil
}

// learn keeps a valid record that is newer than what we have.
func (n *Node) learn(r *Record, now time.Time) error {
	if r.ID == n.ID.ID {
		return nil
	}
	if err := r.Valid(now); err != nil {
		return err
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	if old := n.table[r.ID]; old != nil && old.Seq >= r.Seq {
		return nil
	}
	if len(n.table) >= maxTable {
		n.evict(now)
	}
	rc := *r
	n.table[r.ID] = &rc
	return nil
}

// evict drops expired records, then the farthest one. Call with n.mu held.
func (n *Node) evict(now time.Time) {
	var far ID
	have := false
	for id, r := range n.table {
		if r.Expires < now.Unix() {
			delete(n.table, id)
			return
		}
		if d := id.Xor(n.ID.ID); !have || far.Xor(n.ID.ID).Less(d) {
			far, have = id, true
		}
	}
	delete(n.table, far)
}

// closest known records to target, optionally with our own.
func (n *Node) closest(target ID, k int, withSelf bool) []Record {
	now := time.Now().Unix()
	n.mu.Lock()
	var rs []Record
	for _, r := range n.table {
		if r.Expires > now {
			rs = append(rs, *r)
		}
	}
	n.mu.Unlock()
	if withSelf {
		rs = append(rs, n.Self())
	}
	sort.Slice(rs, func(i, j int) bool { return rs[i].ID.Xor(target).Less(rs[j].ID.Xor(target)) })
	return rs[:min(k, len(rs))]
}

// lookup asks ever closer nodes for target until it learns nothing closer.
func (n *Node) lookup(target ID) []Record {
	asked := map[ID]bool{n.ID.ID: true}
	for round := 0; round < 8; round++ {
		cands := n.closest(target, K, false)
		var todo []Record
		for _, r := range cands {
			if !asked[r.ID] && len(todo) < 3 {
				todo = append(todo, r)
			}
		}
		if len(todo) == 0 {
			break
		}
		var wg sync.WaitGroup
		for _, r := range todo {
			asked[r.ID] = true
			wg.Add(1)
			go func(r Record) {
				defer wg.Done()
				c, err := n.dialRecord(&r)
				if err != nil {
					return
				}
				res, err := n.call(c, &Msg{Op: "find", Target: &target})
				if err != nil {
					return
				}
				for i := range res.Records {
					n.learn(&res.Records[i], time.Now())
				}
			}(r)
		}
		wg.Wait()
	}
	return n.closest(target, K, false)
}

// Resolve finds a node's current record.
func (n *Node) Resolve(id ID) *Record {
	n.mu.Lock()
	r := n.table[id]
	n.mu.Unlock()
	if r != nil && r.Expires > time.Now().Add(10*time.Minute).Unix() {
		rc := *r
		return &rc
	}
	for _, near := range n.lookup(id) {
		if near.ID == id {
			continue
		}
		c, err := n.dialRecord(&near)
		if err != nil {
			continue
		}
		res, err := n.call(c, &Msg{Op: "get", Target: &id})
		if err == nil && res.Record != nil && res.Record.ID == id {
			n.learn(res.Record, time.Now())
		}
	}
	n.mu.Lock()
	defer n.mu.Unlock()
	if r := n.table[id]; r != nil {
		rc := *r
		return &rc
	}
	return nil
}

// Self is our signed record as it stands now.
func (n *Node) Self() Record {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.selfLocked()
}

func (n *Node) selfLocked() Record {
	r := Record{ID: n.ID.ID, SignPub: n.ID.Sign.Public().(ed25519.PublicKey), BoxPub: n.ID.Box.PublicKey().Bytes(),
		Name: n.cfg.Name, Seq: n.seq, Expires: time.Now().Add(recordTTL).Unix()}
	r.Addrs = n.addrsLocked()
	if !n.reachable {
		r.Relays = slices.Clone(n.relays)
		if len(r.Relays) > maxRelays {
			r.Relays = r.Relays[:maxRelays]
		}
	}
	r.sign(n.ID)
	return r
}

// addrsLocked lists where we might be reached: the router mapping, what peers see, IPv6, the LAN.
func (n *Node) addrsLocked() []string {
	port := n.Port()
	var out []string
	if n.cfg.NoAddrs {
		return nil
	}
	add := func(a string) {
		if a != "" && !slices.Contains(out, a) && len(out) < maxAddrs {
			out = append(out, a)
		}
	}
	for _, a := range n.cfg.PublicAddrs {
		add(a)
	}
	add(n.natAddr)
	seen := make([]string, 0, len(n.seen))
	for a := range n.seen {
		seen = append(seen, a)
	}
	sort.Slice(seen, func(i, j int) bool { return n.seen[seen[i]] > n.seen[seen[j]] })
	for _, a := range seen {
		add(a)
	}
	for _, ip := range localIPs() {
		add(net.JoinHostPort(ip.String(), strconv.Itoa(port)))
	}
	return out
}

// localIPs: global IPv6 first (often reachable directly), then private IPv4 (same-LAN peers).
func localIPs() []netip.Addr {
	ifs, err := net.InterfaceAddrs()
	if err != nil || len(ifs) == 0 {
		// Android forbids listing interfaces (netlink): ask the OS which source address it would
		// use towards the internet instead. "Dialing" UDP sends nothing.
		for _, probe := range []string{"[2001:4860:4860::8888]:53", "8.8.8.8:53"} {
			if c, err := net.Dial("udp", probe); err == nil {
				if ua, ok := c.LocalAddr().(*net.UDPAddr); ok {
					if ip, ok := netip.AddrFromSlice(ua.IP); ok {
						ifs = append(ifs, &net.IPNet{IP: ip.Unmap().AsSlice(), Mask: net.CIDRMask(ip.BitLen(), ip.BitLen())})
					}
				}
				c.Close()
			}
		}
	}
	var v6, v4 []netip.Addr
	for _, a := range ifs {
		p, err := netip.ParsePrefix(a.String())
		if err != nil {
			continue
		}
		ip := p.Addr()
		switch {
		case ip.IsLoopback() || ip.IsLinkLocalUnicast():
		case ip.Is6() && ip.IsGlobalUnicast() && !ip.IsPrivate():
			v6 = append(v6, ip)
		case ip.Is4() && ip.IsPrivate():
			v4 = append(v4, ip)
		}
	}
	return append(v6, v4...)
}

func (n *Node) isReachable() bool {
	n.mu.Lock()
	defer n.mu.Unlock()
	return n.reachable
}

// publish stores our record at the K nodes closest to our ID.
func (n *Node) publish() {
	n.mu.Lock()
	n.seq++
	n.mu.Unlock()
	self := n.Self()
	for _, r := range n.lookup(n.ID.ID) {
		if c, err := n.dialRecord(&r); err == nil {
			n.call(c, &Msg{Op: "store", Record: &self})
		}
	}
}

// --- background work ---

func (n *Node) background() {
	n.bootstrap()
	if n.cfg.NAT {
		if a, err := mapPort(n.ctx, n.Port()); err == nil {
			n.mu.Lock()
			n.natAddr = a
			n.mu.Unlock()
			n.logf("router opened %s", a)
		}
	}
	n.checkReachable()
	n.publish()
	if !n.isReachable() {
		n.findRelays() // publish connected us to more peers
		n.publish()
	}
	n.fetchMail()
	if n.cfg.LAN {
		go n.lan()
	}
	pub := time.NewTicker(republish)
	mail := time.NewTicker(mailPoll)
	health := time.NewTicker(5 * time.Minute)
	relayCheck := time.NewTicker(15 * time.Second)
	defer relayCheck.Stop()
	defer pub.Stop()
	defer mail.Stop()
	defer health.Stop()
	for {
		select {
		case <-n.ctx.Done():
			return
		case <-pub.C:
			n.publish()
		case <-mail.C:
			n.fetchMail()
			n.mail.expire()
		case <-relayCheck.C:
			// Unreachable and short of relays: ask the peers we know now (more than at start).
			n.mu.Lock()
			need := !n.reachable && len(n.relays) < 2
			n.mu.Unlock()
			if need {
				before := len(n.Self().Relays)
				n.findRelays()
				if len(n.Self().Relays) != before {
					n.publish()
					n.state()
				}
			} else if n.peerCount() > 0 && !n.isReachable() && !n.cfg.NoDialback {
				n.checkReachable() // e.g. the first node, which had nobody to ask at start
			}
		case <-health.C:
			if n.peerCount() == 0 {
				n.bootstrap()
			}
			n.checkReachable()
			var rnd ID
			rand.Read(rnd[:])
			n.lookup(rnd) // keeps the table fresh
		}
	}
}

func (n *Node) peerCount() int {
	n.mu.Lock()
	defer n.mu.Unlock()
	return len(n.conns)
}

// AddPeer connects to a node at addr (from a contact link, the LAN or the bootstrap list).
func (n *Node) AddPeer(addr string) error {
	_, err := n.dialAddr(addr, nil)
	return err
}

func (n *Node) bootstrap() {
	for _, a := range n.cfg.Bootstrap {
		if err := n.AddPeer(a); err != nil {
			n.logf("bootstrap %s: %v", a, err)
		}
	}
	// Records we still know from an earlier lookup.
	for _, r := range n.closest(n.ID.ID, K, false) {
		n.dialRecord(&r)
	}
}

// checkReachable asks a peer to dial us from a fresh socket; when nobody can, we find relays.
func (n *Node) checkReachable() {
	reach := false
	if !n.cfg.NoDialback {
		n.mu.Lock()
		var cs []*quic.Conn
		for _, c := range n.conns {
			cs = append(cs, c)
		}
		n.mu.Unlock()
		for _, c := range cs[:min(3, len(cs))] {
			if r, err := n.call(c, &Msg{Op: "dialback"}); err == nil && r.Err == "" {
				reach = true
				break
			}
		}
	}
	n.mu.Lock()
	changed := n.reachable != reach
	n.reachable = reach
	n.mu.Unlock()
	if !reach {
		n.findRelays()
	}
	if changed {
		n.publish()
	}
	n.state()
}

// findRelays asks connected reachable peers to relay for us.
func (n *Node) findRelays() {
	n.mu.Lock()
	have := len(n.relays)
	var cands []ID
	for id := range n.conns {
		if !slices.Contains(n.relays, id) {
			cands = append(cands, id)
		}
	}
	n.mu.Unlock()
	for _, id := range cands {
		if have >= 2 {
			break
		}
		c := n.conn(id)
		if c == nil {
			continue
		}
		if _, err := n.call(c, &Msg{Op: "relay_me"}); err == nil {
			n.mu.Lock()
			n.relays = append(n.relays, id)
			n.mu.Unlock()
			have++
			n.logf("relaying through %s", id.Short())
		}
	}
}

func (n *Node) state() {
	if n.cfg.OnState == nil {
		return
	}
	n.mu.Lock()
	s := State{ID: n.ID.ID, Peers: len(n.conns), Reachable: n.reachable, Addrs: n.addrsLocked(), Relays: slices.Clone(n.relays)}
	n.mu.Unlock()
	switch {
	case s.Peers == 0:
		s.Mode = "offline"
	case s.Reachable:
		s.Mode = "direct"
	default:
		s.Mode = "relayed"
	}
	n.cfg.OnState(s)
}

// --- sending ---

// Send delivers a sealed message to id: directly, through its relays, by hole punching, or into
// the mailboxes of the nodes near it. It returns how it went.
func (n *Node) Send(to ID, kind string, box []byte) (string, error) {
	return n.send(to, kind, box, true)
}

// SendLive delivers only while to is online (call signals): never into mailboxes.
func (n *Node) SendLive(to ID, kind string, box []byte) error {
	_, err := n.send(to, kind, box, false)
	return err
}

func (n *Node) send(to ID, kind string, box []byte, mail bool) (string, error) {
	m := &Msg{Op: "deliver", Kind: kind, Box: box}
	if c := n.conn(to); c != nil {
		if _, err := n.call(c, m); err == nil {
			return "direct", nil
		}
	}
	r := n.Resolve(to)
	if r != nil {
		if c, err := n.dialRecord(r); err == nil {
			if _, err := n.call(c, m); err == nil {
				return "direct", nil
			}
		}
		for _, rel := range r.Relays {
			c, err := n.Connect(rel)
			if err != nil {
				continue
			}
			// Try to punch a direct path for next time, and deliver through the relay now.
			go n.punch(c, to)
			if _, err := n.call(c, &Msg{Op: "relay", To: &to, Inner: m}); err == nil {
				return "relayed", nil
			}
		}
	}
	if !mail {
		return "", errors.New(to.Short() + " is not reachable now")
	}
	ok := 0
	for _, near := range n.lookup(to) {
		if near.ID == to {
			continue
		}
		c, err := n.dialRecord(&near)
		if err != nil {
			continue
		}
		if _, err := n.call(c, &Msg{Op: "mail_put", To: &to, Kind: kind, Box: box}); err == nil {
			ok++
		}
		if ok >= 3 {
			break
		}
	}
	if ok > 0 {
		return "mailbox", nil
	}
	if r == nil {
		return "", errors.New("could not find " + to.Short() + " in the network")
	}
	return "", errors.New("could not reach " + to.Short() + " or any mailbox")
}

func (n *Node) punch(via *quic.Conn, to ID) {
	r, err := n.call(via, &Msg{Op: "punch", To: &to})
	if err != nil || r.Addr == "" {
		return
	}
	for i := 0; i < 3 && n.conn(to) == nil; i++ {
		if _, err := n.dialAddr(r.Addr, &to); err == nil {
			n.logf("hole punched to %s", to.Short())
			return
		}
	}
}

func (n *Node) fetchMail() {
	self := n.Self()
	for _, near := range n.lookup(n.ID.ID) {
		c, err := n.dialRecord(&near)
		if err != nil {
			continue
		}
		ts := time.Now().Unix()
		res, err := n.call(c, &Msg{Op: "mail_get", Record: &self, TS: ts, Sig: ed25519.Sign(n.ID.Sign, mailProof(n.ID.ID, ts))})
		if err != nil {
			continue
		}
		for _, it := range res.Items {
			n.message(it.From, it.Kind, it.Box)
		}
	}
}

// FetchMail checks the mailboxes now (the app calls it when it comes to the foreground).
func (n *Node) FetchMail() { go n.fetchMail() }

// Peers lists connected node IDs.
func (n *Node) Peers() []ID {
	n.mu.Lock()
	defer n.mu.Unlock()
	var out []ID
	for id := range n.conns {
		out = append(out, id)
	}
	return out
}

// --- datagrams (call media) ---

// SendDatagram sends payload to id, directly or through a relay we share.
func (n *Node) SendDatagram(to ID, payload []byte) error {
	if c := n.conn(to); c != nil {
		return c.SendDatagram(append([]byte{dgDirect}, payload...))
	}
	r := n.Resolve(to)
	if r == nil {
		return errors.New("unknown node")
	}
	for _, rel := range r.Relays {
		if c := n.conn(rel); c != nil {
			b := append([]byte{dgViaRel}, to[:]...)
			return c.SendDatagram(append(b, payload...))
		}
	}
	go n.Connect(to)
	return errors.New("not connected")
}

func (n *Node) datagrams(c *quic.Conn, pid ID) {
	for {
		b, err := c.ReceiveDatagram(n.ctx)
		if err != nil || len(b) < 1 {
			return
		}
		switch b[0] {
		case dgDirect:
			n.datagram(pid, b[1:])
		case dgViaRel:
			if len(b) < 33 || !n.cfg.Relay {
				continue
			}
			var to ID
			copy(to[:], b[1:33])
			n.mu.Lock()
			allowed := n.relayFor[to] || n.relayFor[pid]
			dst := n.conns[to]
			n.mu.Unlock()
			if allowed && dst != nil {
				out := append([]byte{dgFromRel}, pid[:]...)
				dst.SendDatagram(append(out, b[33:]...))
			}
		case dgFromRel:
			if len(b) < 33 || !n.isRelayOf(pid) {
				continue
			}
			var from ID
			copy(from[:], b[1:33])
			n.datagram(from, b[33:])
		}
	}
}

// --- LAN discovery ---

func (n *Node) lan() {
	pc, err := net.ListenUDP("udp4", &net.UDPAddr{Port: LANPort})
	if err == nil {
		go func() {
			defer pc.Close()
			buf := make([]byte, 128)
			for {
				k, from, err := pc.ReadFromUDP(buf)
				if err != nil {
					return
				}
				var id ID
				if k != 3+32+2 || string(buf[:3]) != "dlm" {
					continue
				}
				copy(id[:], buf[3:35])
				port := binary.BigEndian.Uint16(buf[35:37])
				if id == n.ID.ID || n.conn(id) != nil {
					continue
				}
				go n.dialAddr(fmt.Sprintf("%s:%d", from.IP, port), &id)
			}
		}()
		go func() { <-n.ctx.Done(); pc.Close() }()
	}
	msg := append([]byte("dlm"), n.ID.ID[:]...)
	msg = binary.BigEndian.AppendUint16(msg, uint16(n.Port()))
	t := time.NewTicker(30 * time.Second)
	defer t.Stop()
	for {
		if bc, err := net.DialUDP("udp4", nil, &net.UDPAddr{IP: net.IPv4bcast, Port: LANPort}); err == nil {
			bc.Write(msg)
			bc.Close()
		}
		select {
		case <-n.ctx.Done():
			return
		case <-t.C:
		}
	}
}

func rawCerts(cs []*x509.Certificate) [][]byte {
	out := make([][]byte, len(cs))
	for i, c := range cs {
		out[i] = c.Raw
	}
	return out
}
