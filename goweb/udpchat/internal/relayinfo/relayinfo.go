package relayinfo

import (
	"encoding/json"
	"io"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"time"
)

const (
	relayInfoURL = "https://horeyeus.com/api/driftline?action=relay"
	relayFresh   = 6 * time.Hour
)

type relayCache struct {
	Addr    string    `json:"addr"`
	Fetched time.Time `json:"fetched"`
}

// Addr picks the HorEYEuS relay every connection goes through, so chat servers never see the
// user's IP. HOREYEUS_UDP_RELAY overrides it ("off" connects directly). Otherwise the address published
// by horeyeus.com is used, cached for a few hours in the state directory; while none is published (or
// it was never reachable) the helper connects directly.
func Addr(stateDir string) string {
	switch v := os.Getenv("HOREYEUS_UDP_RELAY"); v {
	case "off":
		return ""
	case "":
	default:
		return v
	}
	path := filepath.Join(stateDir, "relay.json")
	var cached relayCache
	if b, err := os.ReadFile(path); err == nil {
		json.Unmarshal(b, &cached)
	}
	if cached.Fetched.After(time.Now().Add(-relayFresh)) {
		return validRelay(cached.Addr)
	}
	url := relayInfoURL
	if u := os.Getenv("HOREYEUS_UDP_RELAY_INFO"); u != "" { // tests
		url = u
	}
	client := &http.Client{Timeout: 5 * time.Second}
	resp, err := client.Get(url)
	if err != nil {
		return validRelay(cached.Addr) // offline: keep using the last known relay
	}
	defer resp.Body.Close()
	var info struct {
		Relay *string `json:"relay"`
	}
	if resp.StatusCode != 200 || json.NewDecoder(io.LimitReader(resp.Body, 4096)).Decode(&info) != nil {
		return validRelay(cached.Addr)
	}
	next := relayCache{Fetched: time.Now()}
	if info.Relay != nil {
		next.Addr = validRelay(*info.Relay)
	}
	if b, err := json.Marshal(next); err == nil {
		tmp := path + ".tmp"
		if os.WriteFile(tmp, b, 0o600) == nil {
			os.Rename(tmp, path)
		}
	}
	return next.Addr
}

func validRelay(addr string) string {
	if host, port, err := net.SplitHostPort(addr); err == nil && host != "" && port != "" {
		return addr
	}
	return ""
}
