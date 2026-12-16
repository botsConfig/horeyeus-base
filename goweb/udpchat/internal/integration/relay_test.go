package integration

import (
	"fmt"
	"path/filepath"
	"strings"
	"testing"

	"horeyeus/udpchat/internal/chat"
	"horeyeus/udpchat/internal/relay"
	"horeyeus/udpchat/internal/server"
)

// startRelay runs a relay on loopback that treats 127.0.0.1 as its own public address, so loopback
// targets are allowed in the test as they are for servers on the relay's own machine.
func startRelay(t *testing.T) *relay.Server {
	t.Helper()
	r, err := relay.Start(relay.Config{Listen: "127.0.0.1:0", PublicIP: "127.0.0.1", PortLo: 47300, PortHi: 47320,
		DataDir: t.TempDir(), Logf: t.Logf})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(r.Close)
	return r
}

func chatPair(t *testing.T, url, an, bn string) {
	t.Helper()
	a := startHelper(t, url, filepath.Join(t.TempDir(), an))
	b := startHelper(t, url, filepath.Join(t.TempDir(), bn))
	a.login()
	b.login()
	a.register(an)
	b.register(bn)
	a.until(an+" sees "+bn, a.knows(bn))
	toB, toA := chat.ChatID{Name: bn}, chat.ChatID{Name: an}
	a.say(toB, "via-relay-hello")
	b.until(bn+" receives", b.has(toA, an, "via-relay-hello"))
	b.say(toA, "via-relay-reply")
	a.until(an+" receives", a.has(toB, bn, "via-relay-reply"))
}

// Forward: both users reach an ordinary server only through the relay.
func TestRelayForward(t *testing.T) {
	r := startRelay(t)
	appPath, _ := appFile(t)
	srv, err := server.Start(server.Config{Listen: "127.0.0.1:0", AppPath: appPath, DataDir: t.TempDir()})
	if err != nil {
		t.Fatal(err)
	}
	defer srv.Close()
	t.Setenv("HOREYEUS_UDP_RELAY", r.Addr().String())
	chatPair(t, srv.URL, "alice", "bob")
	if fwds, _ := r.Sessions(); fwds < 2 {
		t.Fatalf("want both users relayed, relay has %d sessions", fwds)
	}
}

// Tunnel: a server with no reachable address registers with the relay and is joined at relay:port,
// directly and also by relayed users. A second key cannot take its port.
func TestRelayTunnel(t *testing.T) {
	r := startRelay(t)
	appPath, _ := appFile(t)
	dir := t.TempDir()
	key, fp, err := server.LoadIdentity(dir)
	if err != nil {
		t.Fatal(err)
	}
	tun, err := relay.Register(r.Addr().String(), key, fp)
	if err != nil {
		t.Fatal(err)
	}
	srv, err := server.Start(server.Config{AppPath: appPath, DataDir: dir, PacketConn: tun,
		PublicHost: "127.0.0.1", PublicPort: tun.PublicPort()})
	if err != nil {
		t.Fatal(err)
	}
	defer srv.Close()
	want := fmt.Sprintf("goudp://127.0.0.1:%d/%s", tun.PublicPort(), fp)
	if srv.URL != want {
		t.Fatalf("url %q, want %q", srv.URL, want)
	}
	chatPair(t, srv.URL, "alice", "bob") // straight to the relay's public port

	// A server proving another key gets another port; a fingerprint it cannot prove is refused.
	key2, fp2, _ := server.LoadIdentity(t.TempDir())
	tun2, err := relay.Register(r.Addr().String(), key2, fp2)
	if err != nil {
		t.Fatal(err)
	}
	defer tun2.Close()
	if tun2.PublicPort() == tun.PublicPort() {
		t.Fatal("two keys share a port")
	}
	if _, err := relay.Register(r.Addr().String(), key2, fp); err == nil || !strings.Contains(err.Error(), "fingerprint") {
		t.Fatalf("registering someone else's fingerprint: %v", err)
	}

	// Users who relay everything reach the tunnelled server too.
	t.Setenv("HOREYEUS_UDP_RELAY", r.Addr().String())
	chatPair(t, srv.URL, "carol", "dave")
}
