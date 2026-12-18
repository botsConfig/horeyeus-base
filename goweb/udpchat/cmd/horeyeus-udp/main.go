// horeyeus-udp is the helper the browser spawns: it speaks QUIC to one pinned
// server and a line protocol on stdin and stdout.
//
//	horeyeus-udp <goudp-url> <state-dir>
package main

import (
	"bufio"
	"context"
	"crypto/rand"
	"crypto/sha256"
	"crypto/tls"
	"crypto/x509"
	"encoding/base64"
	"errors"
	"fmt"
	"io"
	"net"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"sync/atomic"
	"time"

	"github.com/quic-go/quic-go"

	"horeyeus/udpchat/internal/chat"
	"horeyeus/udpchat/internal/e2e"
	"horeyeus/udpchat/internal/relay"
	"horeyeus/udpchat/internal/relayinfo"
	"horeyeus/udpchat/internal/wire"
)

var outMu sync.Mutex

func emit(parts ...string) {
	outMu.Lock()
	defer outMu.Unlock()
	if _, err := os.Stdout.WriteString(strings.Join(parts, " ") + "\n"); err != nil {
		os.Exit(1) // the browser is gone
	}
}

func oneLine(s string) string {
	return strings.Map(func(r rune) rune {
		if r < 0x20 || r == 0x7f {
			return ' '
		}
		return r
	}, s)
}

func fatal(err error) {
	emit("ERR", oneLine(err.Error()))
	os.Exit(1)
}

// identity returns the 32-byte seed for this server, creating it once.
func identity(dir, fp string) ([]byte, error) {
	if err := os.MkdirAll(dir, 0o700); err != nil {
		return nil, err
	}
	if err := os.Chmod(dir, 0o700); err != nil {
		return nil, err
	}
	path := filepath.Join(dir, "identity-"+fp)
	b, err := os.ReadFile(path)
	if errors.Is(err, os.ErrNotExist) {
		seed := make([]byte, e2e.SeedSize)
		rand.Read(seed)
		// Write aside and link, so that the file is complete or absent and
		// an identity another process just made is never overwritten.
		f, err := os.CreateTemp(dir, ".identity-*") // mode 0600
		if err != nil {
			return nil, err
		}
		defer os.Remove(f.Name())
		_, err = f.WriteString(base64.StdEncoding.EncodeToString(seed) + "\n")
		if cerr := f.Close(); err == nil {
			err = cerr
		}
		if err != nil {
			return nil, err
		}
		if err := os.Link(f.Name(), path); err != nil && !errors.Is(err, os.ErrExist) {
			// No hard links here (Android app storage): create the file exclusively instead. The seed
			// is one short write, and an identity another process just made is still never overwritten.
			if err := createExclusive(path, base64.StdEncoding.EncodeToString(seed)+"\n"); err != nil &&
				!errors.Is(err, os.ErrExist) {
				return nil, err
			}
		}
		b, err = os.ReadFile(path)
		if err != nil {
			return nil, err
		}
	} else if err != nil {
		return nil, err
	}
	seed, err := base64.StdEncoding.DecodeString(strings.TrimSpace(string(b)))
	if err != nil || len(seed) != e2e.SeedSize {
		return nil, fmt.Errorf("%s is damaged", path)
	}
	return seed, os.Chmod(path, 0o600)
}

func createExclusive(path, content string) error {
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if err != nil {
		return err
	}
	_, err = f.WriteString(content)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		os.Remove(path)
	}
	return err
}

// loadData returns the app's saved blob, or an error wrapping os.ErrNotExist.
func loadData(path string) ([]byte, error) {
	f, err := os.Open(path)
	if err != nil {
		return nil, err
	}
	defer f.Close()
	b, err := io.ReadAll(io.LimitReader(f, chat.MaxData+1))
	if err == nil && len(b) > chat.MaxData {
		err = fmt.Errorf("%s is too large", path)
	}
	return b, err
}

// saveData replaces the blob atomically.
func saveData(path string, b []byte) error {
	f, err := os.CreateTemp(filepath.Dir(path), ".data-*") // mode 0600
	if err != nil {
		return err
	}
	defer os.Remove(f.Name()) // fails once renamed
	_, err = f.Write(b)
	if err == nil {
		err = f.Sync()
	}
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	if err != nil {
		return err
	}
	return os.Rename(f.Name(), path)
}

type link struct {
	conn *quic.Conn
	st   *quic.Stream
}

type helper struct {
	addr, fp string
	relay    string // host:port of the HorEYEuS relay, "" to connect directly
	data     string // where the app's blob is kept
	gotApp   bool

	mu  sync.Mutex // guards cur and writes to its stream
	cur *link
}

// dial connects to the address in the URL and accepts only the pinned key.
func (h *helper) dial() (*link, error) {
	var mismatch atomic.Bool
	tc := &tls.Config{
		MinVersion: tls.VersionTLS13,
		NextProtos: []string{wire.ALPN},
		// The certificate is self-signed: the pin below is the whole check.
		InsecureSkipVerify: true,
		VerifyPeerCertificate: func(raw [][]byte, _ [][]*x509.Certificate) error {
			if len(raw) > 0 {
				if cert, err := x509.ParseCertificate(raw[0]); err == nil && wire.Fingerprint(cert.RawSubjectPublicKeyInfo) == h.fp {
					return nil
				}
			}
			mismatch.Store(true)
			return errors.New("server key does not match the fingerprint")
		},
	}
	ctx, cancel := context.WithTimeout(context.Background(), 10*time.Second)
	defer cancel()
	conn, err := h.dialQUIC(ctx, tc)
	if mismatch.Load() {
		fatal(errors.New("server key does not match the fingerprint in the URL"))
	}
	if err != nil {
		return nil, err
	}
	st, err := conn.OpenStreamSync(ctx)
	if err != nil {
		conn.CloseWithError(0, "")
		return nil, err
	}
	return &link{conn, st}, nil
}

// start opens the conversation: on the first connection it fetches the app.
func (h *helper) start(l *link) error {
	if h.gotApp {
		return wire.WriteFrame(l.st, wire.TypeHello)
	}
	if err := wire.WriteFrame(l.st, wire.TypeGetApp); err != nil {
		return err
	}
	typ, b, err := wire.ReadFrame(l.st, sha256.Size+wire.MaxApp)
	if err != nil {
		return err
	}
	if typ != wire.TypeApp || len(b) < sha256.Size {
		fatal(errors.New("server sent no app"))
	}
	app := b[sha256.Size:]
	if sha256.Sum256(app) != [sha256.Size]byte(b[:sha256.Size]) {
		fatal(errors.New("app hash mismatch"))
	}
	emit("APP", base64.StdEncoding.EncodeToString(app))
	h.gotApp = true
	return nil
}

func (h *helper) setLink(l *link) {
	h.mu.Lock()
	h.cur = l
	h.mu.Unlock()
}

// session runs one connection until it fails.
func (h *helper) session() error {
	l, err := h.dial()
	if err != nil {
		return err
	}
	defer l.conn.CloseWithError(0, "")
	if err := h.start(l); err != nil {
		return err
	}
	h.setLink(l)
	defer h.setLink(nil)
	emit("STATE connected")
	go func() { // call media, see wire.DatagramCall
		for {
			b, err := l.conn.ReceiveDatagram(l.conn.Context())
			if err != nil {
				return
			}
			emit("DGRAM", base64.StdEncoding.EncodeToString(b))
		}
	}()
	for {
		typ, b, err := wire.ReadFrame(l.st, wire.MaxMessage)
		if err != nil {
			return err
		}
		if typ == wire.TypeMsg {
			emit("MSG", base64.StdEncoding.EncodeToString(b))
		}
	}
}

func (h *helper) run() {
	const minWait, maxWait = 500 * time.Millisecond, 30 * time.Second
	wait := minWait
	for {
		began := time.Now()
		err := h.session()
		if time.Since(began) > wire.IdleTimeout {
			wait = minWait
		}
		emit("STATE disconnected", oneLine(err.Error()))
		time.Sleep(wait)
		wait = min(wait*2, maxWait)
	}
}

// send drops the message if there is no connection; the app resends what the
// server has not acknowledged once it has logged in again.
func (h *helper) send(msg []byte) {
	h.mu.Lock()
	defer h.mu.Unlock()
	if h.cur == nil {
		return
	}
	h.cur.st.SetWriteDeadline(time.Now().Add(15 * time.Second))
	if wire.WriteFrame(h.cur.st, wire.TypeMsg, msg) != nil {
		h.cur.conn.CloseWithError(0, "write failed")
		h.cur = nil
	}
}

// datagram sends call media; it is dropped when there is no connection or the queue is full.
func (h *helper) datagram(b []byte) {
	h.mu.Lock()
	l := h.cur
	h.mu.Unlock()
	if l != nil {
		l.conn.SendDatagram(b)
	}
}

// close flushes what was written before giving up the connection.
func (h *helper) close() {
	h.mu.Lock()
	defer h.mu.Unlock()
	if h.cur == nil {
		return
	}
	h.cur.st.Close()
	select {
	case <-h.cur.conn.Context().Done(): // the server closes on our EOF
	case <-time.After(time.Second):
	}
	h.cur.conn.CloseWithError(0, "")
}

func (h *helper) stdin(r io.Reader) {
	sc := bufio.NewScanner(r)
	sc.Buffer(make([]byte, 4096), base64.StdEncoding.EncodedLen(chat.MaxData)+16)
	for sc.Scan() {
		line := sc.Text()
		if line == "" {
			continue
		}
		cmd, data, _ := strings.Cut(line, " ")
		limit := 0
		switch cmd {
		case "MSG":
			limit = wire.MaxMessage
		case "SAVE":
			limit = chat.MaxData
		case "DGRAM":
			limit = wire.MaxDatagram
		default:
			fatal(errors.New("unknown command on stdin"))
		}
		b, err := base64.StdEncoding.DecodeString(data)
		if err != nil || len(b) > limit {
			fatal(fmt.Errorf("bad %s on stdin", cmd))
		}
		if cmd == "MSG" {
			h.send(b)
		} else if cmd == "DGRAM" {
			h.datagram(b)
		} else if err := saveData(h.data, b); err != nil {
			fatal(err)
		}
	}
	if err := sc.Err(); err != nil {
		fatal(fmt.Errorf("stdin: %w", err))
	}
}

// dialQUIC connects directly, or through the HorEYEuS relay when HOREYEUS_UDP_RELAY is set: then the
// chat server sees the relay's address, never the user's. The key pin still decides whom we talk to.
func (h *helper) dialQUIC(ctx context.Context, tc *tls.Config) (*quic.Conn, error) {
	qc := &quic.Config{KeepAlivePeriod: wire.KeepAlive, MaxIdleTimeout: wire.IdleTimeout, MaxIncomingStreams: -1, MaxIncomingUniStreams: -1,
		EnableDatagrams: true}
	if h.relay == "" {
		return quic.DialAddr(ctx, h.addr, tc, qc)
	}
	target, err := net.ResolveUDPAddr("udp", h.addr)
	if err != nil {
		return nil, err
	}
	fc, err := relay.Forward(h.relay)
	if err != nil {
		return nil, err
	}
	qc.InitialPacketSize, qc.DisablePathMTUDiscovery = wire.RelayPacketSize, true
	tr := &quic.Transport{Conn: fc}
	conn, err := tr.Dial(ctx, target, tc, qc)
	if err != nil {
		tr.Close()
		fc.Close()
		return nil, err
	}
	go func() {
		<-conn.Context().Done()
		tr.Close()
		fc.Close()
	}()
	return conn, nil
}

// dialOverride lets a caller that resolved the URL's host itself (Android: Go without cgo has no
// system resolver there) give the IP to dial. Only an IP literal with the URL's own port is accepted;
// the server is still accepted only with the pinned key.
func dialOverride(addr, override string) (string, error) {
	if override == "" {
		return addr, nil
	}
	host, port, err := net.SplitHostPort(override)
	if err != nil || net.ParseIP(host) == nil {
		return "", errors.New("HOREYEUS_UDP_DIAL must be ip:port")
	}
	_, urlPort, err := net.SplitHostPort(addr)
	if err != nil || port != urlPort {
		return "", errors.New("HOREYEUS_UDP_DIAL must use the port of the URL")
	}
	return net.JoinHostPort(host, port), nil
}

func main() {
	if len(os.Args) != 3 {
		fatal(errors.New("usage: horeyeus-udp <goudp-url> <state-dir>"))
	}
	addr, fp, err := wire.ParseURL(os.Args[1])
	if err != nil {
		fatal(err)
	}
	seed, err := identity(os.Args[2], fp)
	if err != nil {
		fatal(err)
	}
	emit("ID", base64.StdEncoding.EncodeToString(seed))
	dialAddr, err := dialOverride(addr, os.Getenv("HOREYEUS_UDP_DIAL"))
	if err != nil {
		fatal(err)
	}
	h := &helper{addr: dialAddr, fp: fp, data: filepath.Join(os.Args[2], fp+".data"), relay: relayinfo.Addr(os.Args[2])}
	switch b, err := loadData(h.data); {
	case err == nil:
		emit("DATA", base64.StdEncoding.EncodeToString(b))
	case !errors.Is(err, os.ErrNotExist):
		fatal(err)
	}
	go h.run()
	h.stdin(os.Stdin)
	h.close()
}
