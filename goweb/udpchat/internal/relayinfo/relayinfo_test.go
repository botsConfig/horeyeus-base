package relayinfo

import (
	"net/http"
	"net/http/httptest"
	"sync/atomic"
	"testing"
)

func TestRelayAddr(t *testing.T) {
	var hits atomic.Int32
	reply := `{"relay":"203.0.113.50:7000"}`
	srv := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		hits.Add(1)
		w.Write([]byte(reply))
	}))
	defer srv.Close()
	t.Setenv("HOREYEUS_UDP_RELAY_INFO", srv.URL)
	t.Setenv("HOREYEUS_UDP_RELAY", "")
	dir := t.TempDir()
	if got := Addr(dir); got != "203.0.113.50:7000" {
		t.Fatalf("published relay: %q", got)
	}
	if got := Addr(dir); got != "203.0.113.50:7000" || hits.Load() != 1 {
		t.Fatalf("cached relay: %q after %d fetches", got, hits.Load())
	}
	t.Setenv("HOREYEUS_UDP_RELAY", "off")
	if Addr(dir) != "" {
		t.Fatal("off must connect directly")
	}
	t.Setenv("HOREYEUS_UDP_RELAY", "198.51.100.1:7000")
	if Addr(dir) != "198.51.100.1:7000" {
		t.Fatal("explicit relay")
	}
	t.Setenv("HOREYEUS_UDP_RELAY", "")
	reply = `{"relay":null}`
	if got := Addr(t.TempDir()); got != "" {
		t.Fatalf("no relay published: %q", got)
	}
}
