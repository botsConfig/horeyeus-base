package main

import (
	"crypto/hmac"
	"crypto/sha256"
	"encoding/hex"
	"encoding/json"
	"errors"
	"fmt"
	"io"
	"log"
	"net"
	"net/http"
	"os"
	"path/filepath"
	"regexp"
	"strconv"
	"strings"
	"sync"
	"time"

	"horeyeus/udpchat/internal/server"
)

// Limits of one hosted server: small, so one VM holds hundreds of them.
var hostedLimits = server.Limits{Clients: 100, Names: 500, QueueBytes: 512 << 10, QueuedTotal: 4 << 20}

const (
	maxSkew      = 2 * time.Minute // accepted clock difference of a signed request
	maxBody      = 4 << 10
	registryFile = "servers.json"
)

var idPattern = regexp.MustCompile(`^[a-z0-9][a-z0-9-]{7,39}$`)

type hostConfig struct {
	DataDir        string
	PublicHost     string
	PortLo, PortHi int
	MaxServers     int
	App            []byte
	Secret         []byte
	Now            func() time.Time // tests
}

type entry struct {
	ID      string    `json:"id"`
	Port    int       `json:"port"`
	Created time.Time `json:"created"`
	URL     string    `json:"url"`
	srv     *server.Server
}

type host struct {
	cfg hostConfig

	mu      sync.Mutex
	servers map[string]*entry
	seen    map[string]time.Time // signatures already used, until they expire
}

func newHost(cfg hostConfig) (*host, error) {
	if len(cfg.Secret) < 32 {
		return nil, errors.New("the API secret must be at least 32 characters")
	}
	if cfg.Now == nil {
		cfg.Now = time.Now
	}
	if err := os.MkdirAll(filepath.Join(cfg.DataDir, "srv"), 0o700); err != nil {
		return nil, err
	}
	h := &host{cfg: cfg, servers: map[string]*entry{}, seen: map[string]time.Time{}}
	b, err := os.ReadFile(filepath.Join(cfg.DataDir, registryFile))
	if err != nil && !errors.Is(err, os.ErrNotExist) {
		return nil, err
	}
	var saved []*entry
	if len(b) > 0 {
		if err := json.Unmarshal(b, &saved); err != nil {
			return nil, fmt.Errorf("%s: %w", registryFile, err)
		}
	}
	for _, e := range saved {
		if err := h.start(e); err != nil {
			log.Printf("server %s on port %d: %v (kept in the registry)", e.ID, e.Port, err)
		}
		h.servers[e.ID] = e
	}
	return h, nil
}

func (h *host) count() int {
	h.mu.Lock()
	defer h.mu.Unlock()
	return len(h.servers)
}

func (h *host) start(e *entry) error {
	s, err := server.Start(server.Config{
		Listen: net.JoinHostPort("0.0.0.0", strconv.Itoa(e.Port)), App: h.cfg.App,
		DataDir: filepath.Join(h.cfg.DataDir, "srv", e.ID), Limits: hostedLimits, PublicHost: h.cfg.PublicHost,
	})
	if err != nil {
		return err
	}
	e.srv, e.URL = s, s.URL
	return nil
}

// saveLocked writes the registry atomically. Caller holds h.mu.
func (h *host) saveLocked() error {
	list := make([]*entry, 0, len(h.servers))
	for _, e := range h.servers {
		list = append(list, e)
	}
	b, err := json.MarshalIndent(list, "", " ")
	if err != nil {
		return err
	}
	tmp := filepath.Join(h.cfg.DataDir, registryFile+".tmp")
	if err := os.WriteFile(tmp, b, 0o600); err != nil {
		return err
	}
	return os.Rename(tmp, filepath.Join(h.cfg.DataDir, registryFile))
}

// create starts a server for id, or returns the one that already has it (retries are harmless).
func (h *host) create(id string) (*entry, error) {
	h.mu.Lock()
	defer h.mu.Unlock()
	if e, ok := h.servers[id]; ok {
		return e, nil
	}
	if len(h.servers) >= h.cfg.MaxServers {
		return nil, errFull
	}
	used := map[int]bool{}
	for _, e := range h.servers {
		used[e.Port] = true
	}
	for port := h.cfg.PortLo; port <= h.cfg.PortHi; port++ {
		if used[port] {
			continue
		}
		e := &entry{ID: id, Port: port, Created: h.cfg.Now().UTC()}
		if err := h.start(e); err != nil {
			continue // port taken by something else: try the next one
		}
		h.servers[id] = e
		if err := h.saveLocked(); err != nil {
			e.srv.Close()
			delete(h.servers, id)
			return nil, err
		}
		return e, nil
	}
	return nil, errFull
}

var errFull = errors.New("this host is full")

func (h *host) remove(id string) error {
	h.mu.Lock()
	e, ok := h.servers[id]
	if ok {
		delete(h.servers, id)
	}
	err := h.saveLocked()
	h.mu.Unlock()
	if !ok {
		return nil
	}
	if e.srv != nil {
		e.srv.Close()
	}
	if rmErr := os.RemoveAll(filepath.Join(h.cfg.DataDir, "srv", id)); err == nil {
		err = rmErr
	}
	return err
}

func (h *host) closeAll() {
	h.mu.Lock()
	defer h.mu.Unlock()
	for _, e := range h.servers {
		if e.srv != nil {
			e.srv.Close()
		}
	}
}

// verify checks the signature of a request and that it was not seen before.
func (h *host) verify(r *http.Request, body []byte) bool {
	ts, err := strconv.ParseInt(r.Header.Get("X-Driftd-Time"), 10, 64)
	if err != nil {
		return false
	}
	now := h.cfg.Now()
	at := time.Unix(ts, 0)
	if at.Before(now.Add(-maxSkew)) || at.After(now.Add(maxSkew)) {
		return false
	}
	want := sign(h.cfg.Secret, r.Method, r.URL.Path, ts, body)
	got := strings.ToLower(r.Header.Get("X-Driftd-Sig"))
	if !hmac.Equal([]byte(want), []byte(got)) {
		return false
	}
	h.mu.Lock()
	defer h.mu.Unlock()
	for sig, until := range h.seen {
		if now.After(until) {
			delete(h.seen, sig)
		}
	}
	if _, replay := h.seen[got]; replay {
		return false
	}
	h.seen[got] = now.Add(2 * maxSkew)
	return true
}

// sign is the request signature: hex HMAC-SHA256 of "METHOD\nPATH\nUNIXTIME\nBODY".
func sign(secret []byte, method, path string, ts int64, body []byte) string {
	m := hmac.New(sha256.New, secret)
	fmt.Fprintf(m, "%s\n%s\n%d\n", method, path, ts)
	m.Write(body)
	return hex.EncodeToString(m.Sum(nil))
}

type view struct {
	ID      string    `json:"id"`
	URL     string    `json:"url"`
	Created time.Time `json:"created"`
	Clients int       `json:"clients"`
	Running bool      `json:"running"`
}

func (e *entry) view() view {
	v := view{ID: e.ID, URL: e.URL, Created: e.Created, Running: e.srv != nil}
	if e.srv != nil {
		v.Clients = e.srv.Clients()
	}
	return v
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.Header().Set("Cache-Control", "no-store")
	w.WriteHeader(status)
	json.NewEncoder(w).Encode(v)
}

func (h *host) ServeHTTP(w http.ResponseWriter, r *http.Request) {
	if r.Method == http.MethodGet && r.URL.Path == "/v1/health" {
		writeJSON(w, 200, map[string]any{"ok": true, "servers": h.count()})
		return
	}
	body, err := io.ReadAll(io.LimitReader(r.Body, maxBody+1))
	if err != nil || len(body) > maxBody {
		writeJSON(w, 400, map[string]string{"error": "bad body"})
		return
	}
	if !h.verify(r, body) {
		writeJSON(w, 401, map[string]string{"error": "unsigned"})
		return
	}
	switch {
	case r.Method == http.MethodGet && r.URL.Path == "/v1/servers":
		h.mu.Lock()
		list := make([]view, 0, len(h.servers))
		for _, e := range h.servers {
			list = append(list, e.view())
		}
		h.mu.Unlock()
		writeJSON(w, 200, list)
	case r.Method == http.MethodPost && r.URL.Path == "/v1/servers":
		var req struct {
			ID string `json:"id"`
		}
		if json.Unmarshal(body, &req) != nil || !idPattern.MatchString(req.ID) {
			writeJSON(w, 400, map[string]string{"error": "bad id"})
			return
		}
		e, err := h.create(req.ID)
		if errors.Is(err, errFull) {
			writeJSON(w, 503, map[string]string{"error": "host full"})
			return
		}
		if err != nil {
			log.Printf("create %s: %v", req.ID, err)
			writeJSON(w, 500, map[string]string{"error": "could not create"})
			return
		}
		h.mu.Lock()
		v := e.view()
		h.mu.Unlock()
		writeJSON(w, 200, v)
	case r.Method == http.MethodDelete && strings.HasPrefix(r.URL.Path, "/v1/servers/"):
		id := strings.TrimPrefix(r.URL.Path, "/v1/servers/")
		if !idPattern.MatchString(id) {
			writeJSON(w, 400, map[string]string{"error": "bad id"})
			return
		}
		if err := h.remove(id); err != nil {
			log.Printf("remove %s: %v", id, err)
			writeJSON(w, 500, map[string]string{"error": "could not remove"})
			return
		}
		w.WriteHeader(204)
	default:
		writeJSON(w, 404, map[string]string{"error": "not found"})
	}
}
