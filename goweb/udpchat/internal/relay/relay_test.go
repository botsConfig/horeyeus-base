package relay

import (
	"net"
	"net/netip"
	"testing"
	"time"
)

func TestPublicTargets(t *testing.T) {
	for ip, want := range map[string]bool{
		"203.0.113.9": true, "2001:4860::8888": true,
		"127.0.0.1": false, "10.1.2.3": false, "192.168.1.1": false, "172.16.0.1": false, "169.254.169.254": false,
		"100.64.1.1": false, "0.0.0.0": false, "224.0.0.1": false, "::1": false, "fd00::1": false, "fe80::1": false,
		"::ffff:10.0.0.1": false,
	} {
		if got := Public(netip.MustParseAddr(ip)); got != want {
			t.Errorf("Public(%s) = %v", ip, got)
		}
	}
}

// The relay refuses private targets and says so; it never sends to them.
func TestForwardRefusesPrivateTarget(t *testing.T) {
	r, err := Start(Config{Listen: "127.0.0.1:0", PortLo: 47400, PortHi: 47410, Logf: t.Logf})
	if err != nil {
		t.Fatal(err)
	}
	defer r.Close()
	fc, err := Forward(r.Addr().String())
	if err != nil {
		t.Fatal(err)
	}
	defer fc.Close()
	fc.WriteTo([]byte("hello"), &net.UDPAddr{IP: net.ParseIP("10.0.0.5"), Port: 4433})
	fc.SetReadDeadline(time.Now().Add(3 * time.Second))
	_, _, err = fc.ReadFrom(make([]byte, 100))
	if d, ok := err.(*ErrDenied); !ok || d.Reason != "target address not allowed" {
		t.Fatalf("want a refusal, got %v", err)
	}
	if fwds, _ := r.Sessions(); fwds != 0 {
		t.Fatal("a session was opened to a private address")
	}
}
