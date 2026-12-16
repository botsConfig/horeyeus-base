// driftd hosts many Driftline (goudp://) chat servers in one process: the free servers that signed-in
// HorEYEuS users create on horeyeus.com. Each server has its own UDP port, key and data directory and
// lower limits than a stand-alone chatd. The site's worker creates and deletes servers through a small
// HTTP API; every request is signed with a shared secret (HMAC-SHA256 over method, path, time and body),
// so the API needs no TLS: nothing secret travels, and an unsigned or replayed request is refused.
package main

import (
	"errors"
	"flag"
	"fmt"
	"log"
	"net/http"
	"os"
	"os/signal"
	"path/filepath"
	"strconv"
	"strings"
	"syscall"
	"time"

	"horeyeus/udpchat/internal/relay"
	"horeyeus/udpchat/internal/server"
)

func main() {
	api := flag.String("api", ":8080", "TCP address of the control API")
	public := flag.String("public-host", "", "host (the VM's public IP) written in server URLs (required)")
	ports := flag.String("ports", "20000-20999", "UDP port range for chat servers")
	data := flag.String("data", "/var/lib/driftd", "directory for the registry and server data")
	app := flag.String("app", "app.wasm", "the chat app shipped to clients")
	secretFile := flag.String("secret-file", "/etc/driftd/secret", "file holding the shared API secret")
	maxServers := flag.Int("max-servers", 600, "servers on this host at most")
	relayListen := flag.String("relay", ":7000", "UDP address of the relay (\"\" for none)")
	relayPorts := flag.String("relay-ports", "31000-32999", "public UDP ports for servers tunnelled through the relay")
	flag.Parse()
	if *public == "" {
		log.Fatal("-public-host is required")
	}
	lo, hi, err := parseRange(*ports)
	if err != nil {
		log.Fatal(err)
	}
	secret, err := os.ReadFile(*secretFile)
	if err != nil {
		log.Fatal(err)
	}
	appBytes, err := server.LoadApp(*app)
	if err != nil {
		log.Fatal(err)
	}
	h, err := newHost(hostConfig{
		DataDir: *data, PublicHost: *public, PortLo: lo, PortHi: hi, MaxServers: *maxServers,
		App: appBytes, Secret: []byte(strings.TrimSpace(string(secret))),
	})
	if err != nil {
		log.Fatal(err)
	}
	if *relayListen != "" {
		rlo, rhi, err := parseRange(*relayPorts)
		if err != nil {
			log.Fatal(err)
		}
		r, err := relay.Start(relay.Config{Listen: *relayListen, PublicIP: *public, PortLo: rlo, PortHi: rhi,
			DataDir: filepath.Join(*data, "relay")})
		if err != nil {
			log.Fatal(err)
		}
		defer r.Close()
		log.Printf("driftd: relay on %s", *relayListen)
	}
	srv := &http.Server{Addr: *api, Handler: h, ReadTimeout: 10 * time.Second, WriteTimeout: 30 * time.Second,
		MaxHeaderBytes: 8 << 10}
	go func() {
		if err := srv.ListenAndServe(); err != nil && !errors.Is(err, http.ErrServerClosed) {
			log.Fatal(err)
		}
	}()
	log.Printf("driftd: %d servers, API on %s", h.count(), *api)
	stop := make(chan os.Signal, 1)
	signal.Notify(stop, os.Interrupt, syscall.SIGTERM)
	<-stop
	srv.Close()
	h.closeAll()
}

func parseRange(s string) (int, int, error) {
	a, b, ok := strings.Cut(s, "-")
	lo, err1 := strconv.Atoi(a)
	hi, err2 := strconv.Atoi(b)
	if !ok || err1 != nil || err2 != nil || lo < 1024 || hi > 65535 || lo > hi {
		return 0, 0, fmt.Errorf("bad port range %q", s)
	}
	return lo, hi, nil
}
