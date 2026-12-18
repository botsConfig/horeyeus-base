package integration

import (
	"bytes"
	"encoding/base64"
	"encoding/json"
	"io"
	"path/filepath"
	"strings"
	"testing"
	"time"

	"horeyeus/udpchat/internal/chat"
	"horeyeus/udpchat/internal/server"
	"horeyeus/udpchat/internal/wire"
)

// next returns the next helper line of the given kind, handing chat messages to the client.
func (s *session) next(kind string, keep func(chat.Msg) bool) string {
	s.t.Helper()
	deadline := time.After(20 * time.Second)
	for {
		select {
		case l, ok := <-s.lines:
			if !ok {
				s.t.Fatal("helper exited")
			}
			k, v, _ := strings.Cut(l, " ")
			if k == "MSG" {
				b, _ := base64.StdEncoding.DecodeString(v)
				var m chat.Msg
				json.Unmarshal(b, &m)
				if kind == "MSG" && keep(m) {
					return string(b)
				}
				s.c.Handle(b)
				continue
			}
			if k == kind {
				return v
			}
		case <-deadline:
			s.t.Fatalf("no %s line", kind)
		}
	}
}

func TestCallSignalsAndMedia(t *testing.T) {
	appPath, _ := appFile(t)
	var welcomed bytes.Buffer
	srv, err := server.Start(server.Config{Listen: "127.0.0.1:0", AppPath: appPath, DataDir: t.TempDir(),
		Tap: func(b []byte) {
			if bytes.Contains(b, []byte(`"t":"welcome"`)) {
				welcomed.Write(b)
			}
		}})
	if err != nil {
		t.Fatal(err)
	}
	defer srv.Close()
	a := startHelper(t, srv.URL, filepath.Join(t.TempDir(), "alice"))
	b := startHelper(t, srv.URL, filepath.Join(t.TempDir(), "bob"))
	a.login()
	b.login()
	a.register("alice")
	b.register("bob")
	a.until("alice sees bob online", func() bool { u := a.c.Users["bob"]; return u != nil && u.Online })
	if !strings.Contains(welcomed.String(), `"caps":["call1"]`) {
		t.Fatalf("welcome without call capability: %s", welcomed.String())
	}

	raw := func(s *session, m chat.Msg) {
		j, _ := json.Marshal(m)
		io.WriteString(s.in, "MSG "+base64.StdEncoding.EncodeToString(j)+"\n")
	}
	raw(a, chat.Msg{T: "signal", To: "bob", Box: []byte("sealed-invite")})
	got := b.next("MSG", func(m chat.Msg) bool { return m.T == "signal" })
	var sig chat.Msg
	json.Unmarshal([]byte(got), &sig)
	if sig.From != "alice" || string(sig.Box) != "sealed-invite" || sig.To != "" {
		t.Fatalf("signal arrived as %s", got)
	}

	dg := append([]byte{wire.DatagramCall, 3}, "bob"...)
	dg = append(dg, "media-bytes"...)
	want := append(append([]byte{wire.DatagramCall, 5}, "alice"...), "media-bytes"...)
	// Datagrams may be lost: send until one arrives.
	done := make(chan string, 1)
	go func() { done <- b.next("DGRAM", nil) }()
	tick := time.NewTicker(100 * time.Millisecond)
	defer tick.Stop()
	for waiting := true; waiting; {
		select {
		case v := <-done:
			d, _ := base64.StdEncoding.DecodeString(v)
			if !bytes.Equal(d, want) {
				t.Fatalf("datagram arrived as %q", d)
			}
			waiting = false
		case <-tick.C:
			io.WriteString(a.in, "DGRAM "+base64.StdEncoding.EncodeToString(dg)+"\n")
		}
	}

	// Calls are live only: a signal to someone offline comes back as an error, not a queued message.
	b.stop()
	a.until("alice sees bob offline", func() bool { return !a.c.Users["bob"].Online })
	raw(a, chat.Msg{T: "signal", To: "bob", Box: []byte("sealed-invite")})
	e := a.next("MSG", func(m chat.Msg) bool { return m.T == "error" })
	if !strings.Contains(e, `"code":"offline"`) {
		t.Fatalf("want offline error, got %s", e)
	}
}
