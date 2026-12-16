package integration

import (
	"bufio"
	"bytes"
	"crypto/rand"
	"encoding/base64"
	"io"
	"os"
	"os/exec"
	"path/filepath"
	"strings"
	"sync"
	"testing"
	"time"

	"horeyeus/udpchat/internal/chat"
	"horeyeus/udpchat/internal/server"
)

var bin string // directory with the freshly built binaries

func TestMain(m *testing.M) {
	dir, err := os.MkdirTemp("", "udpchat")
	if err != nil {
		panic(err)
	}
	bin = dir
	os.Setenv("HOREYEUS_UDP_RELAY", "off") // never ask horeyeus.com from tests; relay tests set their own
	build := exec.Command("go", "build", "-buildvcs=false", "-o", dir+"/", "../../cmd/chatd", "../../cmd/horeyeus-udp")
	build.Stdout, build.Stderr = os.Stdout, os.Stderr
	code := 1
	if build.Run() == nil {
		code = m.Run()
	}
	os.RemoveAll(dir)
	os.Exit(code)
}

// session is one helper process; the test plays the app on top of it.
type session struct {
	t     *testing.T
	cmd   *exec.Cmd
	in    io.WriteCloser
	lines chan string
	app   []byte
	data  []byte // the DATA line, nil if there was none
	c     *chat.Client
}

func startHelper(t *testing.T, url, state string) *session {
	t.Helper()
	cmd := exec.Command(filepath.Join(bin, "horeyeus-udp"), url, state)
	in, _ := cmd.StdinPipe()
	out, _ := cmd.StdoutPipe()
	cmd.Stderr = os.Stderr
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	s := &session{t: t, cmd: cmd, in: in, lines: make(chan string, 1024)}
	go func() {
		r := bufio.NewReader(out)
		for {
			l, err := r.ReadString('\n')
			if err != nil {
				close(s.lines)
				return
			}
			s.lines <- strings.TrimSuffix(l, "\n")
		}
	}()
	t.Cleanup(func() { cmd.Process.Kill() })
	return s
}

func (s *session) line() string {
	s.t.Helper()
	select {
	case l, ok := <-s.lines:
		if !ok {
			s.t.Fatal("helper closed stdout")
		}
		return l
	case <-time.After(20 * time.Second):
		s.t.Fatal("no line from helper")
	}
	return ""
}

func (s *session) expect(prefix string) string {
	s.t.Helper()
	l := s.line()
	rest, ok := strings.CutPrefix(l, prefix)
	if !ok {
		s.t.Fatalf("want %q, got %.200q", prefix, l)
	}
	return rest
}

// login reads ID, DATA, APP and STATE and starts the app's client.
func (s *session) login() {
	s.t.Helper()
	seed, err := base64.StdEncoding.DecodeString(s.expect("ID "))
	if err != nil || len(seed) != 32 {
		s.t.Fatal("bad ID line")
	}
	next := s.line()
	if d, ok := strings.CutPrefix(next, "DATA "); ok {
		if s.data, err = base64.StdEncoding.DecodeString(d); err != nil {
			s.t.Fatal(err)
		}
		next = s.line()
	}
	app, ok := strings.CutPrefix(next, "APP ")
	if !ok {
		s.t.Fatalf("want APP, got %.200q", next)
	}
	if s.app, err = base64.StdEncoding.DecodeString(app); err != nil {
		s.t.Fatal(err)
	}
	s.expect("STATE connected")
	s.c, err = chat.New(seed, func(b []byte) {
		io.WriteString(s.in, "MSG "+base64.StdEncoding.EncodeToString(b)+"\n")
	})
	if err != nil {
		s.t.Fatal(err)
	}
	s.c.Save = s.save
	s.c.Load(s.data) // TestSavedData stores blobs that are not pins
	s.c.Connect()
}

func (s *session) save(b []byte) {
	io.WriteString(s.in, "SAVE "+base64.StdEncoding.EncodeToString(b)+"\n")
}

// stop closes stdin and waits, so that what was written is on disk.
func (s *session) stop() {
	s.t.Helper()
	s.in.Close()
	for range s.lines {
	}
	if err := s.cmd.Wait(); err != nil {
		s.t.Fatalf("helper exit on EOF: %v", err)
	}
}

// until feeds the client from the helper until cond holds.
func (s *session) until(what string, cond func() bool) {
	s.t.Helper()
	deadline := time.After(20 * time.Second)
	for !cond() {
		select {
		case l, ok := <-s.lines:
			if !ok {
				s.t.Fatalf("%s: helper exited", what)
			}
			if d, ok := strings.CutPrefix(l, "MSG "); ok {
				b, err := base64.StdEncoding.DecodeString(d)
				if err != nil {
					s.t.Fatal(err)
				}
				s.c.Handle(b)
			} else if l == "STATE connected" {
				s.c.Connect()
			} else if r, ok := strings.CutPrefix(l, "STATE disconnected "); ok {
				s.c.Disconnect(r)
			} else {
				s.t.Fatalf("%s: unexpected line %.200q", what, l)
			}
		case <-deadline:
			s.t.Fatalf("%s: timed out, notice %q", what, s.c.Notice)
		}
	}
}

func (s *session) has(id chat.ChatID, from, text string) func() bool {
	return func() bool {
		ch := s.c.Chats[id]
		if ch == nil {
			return false
		}
		for _, m := range ch.Messages {
			if m.From == from && m.Text == text && !m.Warning {
				return true
			}
		}
		return false
	}
}

func (s *session) register(name string) {
	s.t.Helper()
	s.until("name prompt", func() bool { return s.c.NeedName })
	if err := s.c.Register(name); err != nil {
		s.t.Fatal(err)
	}
	s.until("welcome "+name, func() bool { return s.c.Ready })
}

func (s *session) knows(name string) func() bool {
	return func() bool { return s.c.Users[name] != nil }
}

func (s *session) say(to chat.ChatID, text string) {
	s.t.Helper()
	if err := s.c.SendText(to, text); err != nil {
		s.t.Fatal(err)
	}
}

func appFile(t *testing.T) (string, []byte) {
	app := make([]byte, 3<<20)
	rand.Read(app)
	p := filepath.Join(t.TempDir(), "app.wasm")
	if err := os.WriteFile(p, app, 0o600); err != nil {
		t.Fatal(err)
	}
	return p, app
}

func TestChat(t *testing.T) {
	appPath, app := appFile(t)
	var mu sync.Mutex
	var seen bytes.Buffer
	cfg := server.Config{
		Listen: "127.0.0.1:0", AppPath: appPath, DataDir: t.TempDir(),
		Tap: func(b []byte) { mu.Lock(); seen.Write(b); mu.Unlock() },
	}
	srv, err := server.Start(cfg)
	if err != nil {
		t.Fatal(err)
	}
	defer func() { srv.Close() }()
	url := srv.URL

	aliceState := filepath.Join(t.TempDir(), "alice")
	a := startHelper(t, url, aliceState)
	b := startHelper(t, url, filepath.Join(t.TempDir(), "bob"))
	a.login()
	b.login()
	if !bytes.Equal(a.app, app) {
		t.Fatal("app differs")
	}
	a.register("alice")
	b.register("bob")
	a.until("alice sees bob", a.knows("bob"))
	b.until("bob sees alice", b.knows("alice"))

	toBob, toAlice := chat.ChatID{Name: "bob"}, chat.ChatID{Name: "alice"}
	a.say(toBob, "PLAINTEXT-from-alice-7f3a")
	b.until("bob receives", b.has(toAlice, "alice", "PLAINTEXT-from-alice-7f3a"))
	if b.c.Chats[toAlice].Unread != 1 {
		t.Error("unread count")
	}
	b.say(toAlice, "PLAINTEXT-from-bob-91cd")
	a.until("alice receives", a.has(toBob, "bob", "PLAINTEXT-from-bob-91cd"))
	a.until("acked", func() bool { return a.c.Chats[toBob].Messages[0].Pending == 0 })
	if a.c.SafetyNumber("bob") != b.c.SafetyNumber("alice") {
		t.Error("safety numbers differ")
	}

	room := chat.ChatID{Room: true, Name: "lounge"}
	if err := a.c.Join("lounge"); err != nil {
		t.Fatal(err)
	}
	b.until("room listed", func() bool { return b.c.Rooms["lounge"] != nil })
	if err := b.c.Join("lounge"); err != nil {
		t.Fatal(err)
	}
	a.until("bob joined", func() bool { return len(a.c.Rooms["lounge"]) == 2 })
	a.say(room, "PLAINTEXT-in-room-c402")
	b.until("room message", b.has(room, "alice", "PLAINTEXT-in-room-c402"))

	// Another identity cannot take a name that is bound.
	m := startHelper(t, url, filepath.Join(t.TempDir(), "mallory"))
	m.login()
	m.until("name prompt", func() bool { return m.c.NeedName })
	if err := m.c.Register("alice"); err != nil {
		t.Fatal(err)
	}
	m.until("taken", func() bool { return m.c.Notice == "that username is taken" })
	if m.c.Ready {
		t.Fatal("mallory logged in as alice")
	}

	// Offline delivery, and the same identity gets its name back.
	a.in.Close()
	if err := a.cmd.Wait(); err != nil {
		t.Fatalf("helper exit on EOF: %v", err)
	}
	b.until("alice offline", func() bool { return !b.c.Users["alice"].Online })
	b.say(toAlice, "PLAINTEXT-while-away-55e0")
	b.until("queued", func() bool {
		msgs := b.c.Chats[toAlice].Messages
		return msgs[len(msgs)-1].Pending == 0
	})
	a = startHelper(t, url, aliceState)
	a.login()
	a.until("name restored", func() bool { return a.c.Ready && a.c.Name == "alice" })
	a.until("offline message", a.has(toBob, "bob", "PLAINTEXT-while-away-55e0"))

	// Server restart on the same port: helpers reconnect, names stay bound,
	// and what is typed meanwhile arrives afterwards.
	addr := strings.TrimPrefix(url, "goudp://")
	cfg.Listen = addr[:strings.Index(addr, "/")]
	srv.Close()
	b.until("bob disconnected", func() bool { return !b.c.Connected })
	b.say(toAlice, "PLAINTEXT-during-outage-0b19")
	if srv, err = server.Start(cfg); err != nil {
		t.Fatal(err)
	}
	if srv.URL != url {
		t.Fatalf("URL changed: %s -> %s", url, srv.URL)
	}
	b.until("bob back", func() bool { return b.c.Ready })
	a.until("after restart", a.has(toBob, "bob", "PLAINTEXT-during-outage-0b19"))

	mu.Lock()
	defer mu.Unlock()
	if seen.Len() == 0 {
		t.Fatal("tap saw nothing")
	}
	if bytes.Contains(seen.Bytes(), []byte("PLAINTEXT")) {
		t.Fatal("the server saw plaintext")
	}
	names, _ := os.ReadFile(filepath.Join(cfg.DataDir, "names.json"))
	if bytes.Contains(names, []byte("PLAINTEXT")) {
		t.Fatal("plaintext on disk")
	}
	for path, mode := range map[string]os.FileMode{
		filepath.Join(cfg.DataDir, "key.pem"): 0o600,
		aliceState:                            0o700,
	} {
		if fi, err := os.Stat(path); err != nil || fi.Mode().Perm() != mode {
			t.Errorf("%s: want mode %o", path, mode)
		}
	}
	ids, _ := filepath.Glob(filepath.Join(aliceState, "identity-*"))
	if len(ids) != 1 {
		t.Fatalf("state dir: %v", ids)
	}
	if fi, err := os.Stat(ids[0]); err != nil || fi.Mode().Perm() != 0o600 {
		t.Error("identity file mode")
	}
}

// The chatd binary prints a usable URL, and a wrong fingerprint is rejected.
func TestChatdAndWrongFingerprint(t *testing.T) {
	appPath, app := appFile(t)
	cmd := exec.Command(filepath.Join(bin, "chatd"), "-listen", "127.0.0.1:0", "-app", appPath, "-data", t.TempDir())
	out, _ := cmd.StdoutPipe()
	cmd.Stderr = os.Stderr
	if err := cmd.Start(); err != nil {
		t.Fatal(err)
	}
	defer func() { cmd.Process.Kill(); cmd.Wait() }()
	url, err := bufio.NewReader(out).ReadString('\n')
	if err != nil {
		t.Fatal(err)
	}
	url = strings.TrimSpace(url)

	ok := startHelper(t, url, t.TempDir())
	ok.login()
	if !bytes.Equal(ok.app, app) {
		t.Fatal("app differs")
	}

	wrong := url[:strings.LastIndex(url, "/")+1] + base64.RawURLEncoding.EncodeToString(make([]byte, 32))
	s := startHelper(t, wrong, t.TempDir())
	s.expect("ID ")
	s.expect("ERR ")
	for l := range s.lines {
		t.Errorf("line after ERR: %.100q", l)
	}
	if err := s.cmd.Wait(); err == nil {
		t.Fatal("wrong fingerprint: exit status 0")
	}
}

func TestSavedData(t *testing.T) {
	appPath, _ := appFile(t)
	srv, err := server.Start(server.Config{Listen: "127.0.0.1:0", AppPath: appPath, DataDir: t.TempDir()})
	if err != nil {
		t.Fatal(err)
	}
	defer srv.Close()
	state := t.TempDir()
	path := filepath.Join(state, srv.URL[strings.LastIndex(srv.URL, "/")+1:]+".data")

	s := startHelper(t, srv.URL, state)
	s.login()
	if s.data != nil {
		t.Fatal("DATA without a saved blob")
	}
	blob := make([]byte, chat.MaxData)
	rand.Read(blob)
	s.save([]byte("first"))
	s.save(blob)
	s.stop()
	if fi, err := os.Stat(path); err != nil || fi.Mode().Perm() != 0o600 {
		t.Fatalf("data file: %v", err)
	}
	if left, _ := filepath.Glob(filepath.Join(state, ".data-*")); len(left) != 0 {
		t.Errorf("temporary files: %v", left)
	}

	s = startHelper(t, srv.URL, state)
	s.login()
	if !bytes.Equal(s.data, blob) {
		t.Fatal("blob changed over a restart")
	}
	// One byte too many is refused and the old blob stays.
	s.save(append(blob, 0))
	for l := range s.lines {
		if strings.HasPrefix(l, "ERR ") {
			break
		}
	}
	if err := s.cmd.Wait(); err == nil {
		t.Fatal("oversize SAVE: exit status 0")
	}
	if got, _ := os.ReadFile(path); !bytes.Equal(got, blob) {
		t.Fatal("oversize SAVE changed the blob")
	}
}

func TestKeyChangeAfterRestart(t *testing.T) {
	appPath, _ := appFile(t)
	cfg := server.Config{Listen: "127.0.0.1:0", AppPath: appPath, DataDir: t.TempDir()}
	srv, err := server.Start(cfg)
	if err != nil {
		t.Fatal(err)
	}
	defer func() { srv.Close() }()
	url := srv.URL
	addr := strings.TrimPrefix(url, "goudp://")
	cfg.Listen = addr[:strings.Index(addr, "/")]

	aliceState := t.TempDir()
	start := func(state, name string) *session {
		s := startHelper(t, url, state)
		s.login()
		s.until("login "+name, func() bool { return s.c.Ready || s.c.NeedName })
		if !s.c.Ready {
			s.register(name)
		}
		return s
	}
	a := start(aliceState, "alice")
	b := start(t.TempDir(), "bob")
	a.until("alice sees bob", a.knows("bob"))
	number := a.c.SafetyNumber("bob")
	a.c.Verify("bob")
	a.stop()
	b.stop()

	// The same server, but the names are gone and someone else is now "bob".
	srv.Close()
	if err := os.Remove(filepath.Join(cfg.DataDir, "names.json")); err != nil {
		t.Fatal(err)
	}
	if srv, err = server.Start(cfg); err != nil {
		t.Fatal(err)
	}
	b = start(t.TempDir(), "bob")
	a = start(aliceState, "alice")
	a.until("change noticed", func() bool { u := a.c.Users["bob"]; return u != nil && u.KeyChanged })
	toBob := chat.ChatID{Name: "bob"}
	if err := a.c.SendText(toBob, "no"); err == nil {
		t.Fatal("sent to a changed key")
	}
	if a.c.SafetyNumber("bob") == number {
		t.Fatal("safety number did not change")
	}
	a.c.AcceptKey("bob")
	a.say(toBob, "after accepting")
	b.until("delivered", b.has(chat.ChatID{Name: "alice"}, "alice", "after accepting"))
	a.stop()

	a = start(aliceState, "alice")
	a.until("bob listed", a.knows("bob"))
	if u := a.c.Users["bob"]; u.KeyChanged || u.Verified {
		t.Fatalf("accepted key not kept: %+v", u)
	}
}
