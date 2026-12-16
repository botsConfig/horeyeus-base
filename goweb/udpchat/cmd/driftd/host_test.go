package main

import (
	"bytes"
	"encoding/json"
	"net/http"
	"net/http/httptest"
	"os"
	"path/filepath"
	"strconv"
	"strings"
	"testing"
	"time"

	"horeyeus/udpchat/internal/wire"
)

const testSecret = "0123456789abcdef0123456789abcdef-test"

func testApp(t *testing.T) []byte {
	t.Helper()
	// Any bytes do for the server; clients are not started here.
	return []byte("\x00asm\x01\x00\x00\x00 test app")
}

func newTestHost(t *testing.T, dir string, max int) *host {
	t.Helper()
	h, err := newHost(hostConfig{DataDir: dir, PublicHost: "203.0.113.7", PortLo: 47100, PortHi: 47199,
		MaxServers: max, App: testApp(t), Secret: []byte(testSecret)})
	if err != nil {
		t.Fatal(err)
	}
	t.Cleanup(h.closeAll)
	return h
}

func call(t *testing.T, h *host, method, path string, body []byte, secret string, ts time.Time) *httptest.ResponseRecorder {
	t.Helper()
	r := httptest.NewRequest(method, path, bytes.NewReader(body))
	if secret != "" {
		r.Header.Set("X-Driftd-Time", strconv.FormatInt(ts.Unix(), 10))
		r.Header.Set("X-Driftd-Sig", sign([]byte(secret), method, path, ts.Unix(), body))
	}
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r)
	return w
}

func TestSignatureRules(t *testing.T) {
	h := newTestHost(t, t.TempDir(), 10)
	now := time.Now()
	if w := call(t, h, "GET", "/v1/servers", nil, "", now); w.Code != 401 {
		t.Fatalf("unsigned: %d", w.Code)
	}
	if w := call(t, h, "GET", "/v1/servers", nil, "wrong-secret-wrong-secret-wrong-secret", now); w.Code != 401 {
		t.Fatalf("wrong secret: %d", w.Code)
	}
	if w := call(t, h, "GET", "/v1/servers", nil, testSecret, now.Add(-10*time.Minute)); w.Code != 401 {
		t.Fatalf("old request: %d", w.Code)
	}
	// The same signed request twice: the second is a replay.
	r := httptest.NewRequest("GET", "/v1/servers", nil)
	r.Header.Set("X-Driftd-Time", strconv.FormatInt(now.Unix(), 10))
	r.Header.Set("X-Driftd-Sig", sign([]byte(testSecret), "GET", "/v1/servers", now.Unix(), nil))
	w := httptest.NewRecorder()
	h.ServeHTTP(w, r.Clone(r.Context()))
	if w.Code != 200 {
		t.Fatalf("signed: %d", w.Code)
	}
	w = httptest.NewRecorder()
	h.ServeHTTP(w, r.Clone(r.Context()))
	if w.Code != 401 {
		t.Fatalf("replay: %d", w.Code)
	}
	// A body changed after signing.
	r2 := httptest.NewRequest("POST", "/v1/servers", strings.NewReader(`{"id":"evil-server-1"}`))
	r2.Header.Set("X-Driftd-Time", strconv.FormatInt(now.Unix(), 10))
	r2.Header.Set("X-Driftd-Sig", sign([]byte(testSecret), "POST", "/v1/servers", now.Unix(), []byte(`{"id":"good-server-1"}`)))
	w = httptest.NewRecorder()
	h.ServeHTTP(w, r2)
	if w.Code != 401 {
		t.Fatalf("tampered body: %d", w.Code)
	}
	if w := call(t, h, "GET", "/v1/health", nil, "", now); w.Code != 200 {
		t.Fatalf("health: %d", w.Code)
	}
}

func TestCreateListDeleteRestart(t *testing.T) {
	dir := t.TempDir()
	h := newTestHost(t, dir, 2)
	var a view
	w := call(t, h, "POST", "/v1/servers", []byte(`{"id":"alice-server-1"}`), testSecret, time.Now())
	if w.Code != 200 || json.Unmarshal(w.Body.Bytes(), &a) != nil {
		t.Fatalf("create: %d %s", w.Code, w.Body)
	}
	if _, fp, err := wire.ParseURL(a.URL); err != nil || !strings.HasPrefix(a.URL, "goudp://203.0.113.7:471") || fp == "" {
		t.Fatalf("url %q: %v", a.URL, err)
	}
	// Creating the same id again returns the same server.
	var again view
	w = call(t, h, "POST", "/v1/servers", []byte(`{"id":"alice-server-1"}`), testSecret, time.Now().Add(time.Second))
	if json.Unmarshal(w.Body.Bytes(), &again) != nil || again.URL != a.URL {
		t.Fatalf("idempotent create: %s", w.Body)
	}
	if w := call(t, h, "POST", "/v1/servers", []byte(`{"id":"bob-server-01"}`), testSecret, time.Now()); w.Code != 200 {
		t.Fatalf("second: %d", w.Code)
	}
	if w := call(t, h, "POST", "/v1/servers", []byte(`{"id":"carol-server1"}`), testSecret, time.Now()); w.Code != 503 {
		t.Fatalf("over the host limit: %d", w.Code)
	}
	if w := call(t, h, "POST", "/v1/servers", []byte(`{"id":"../../etc"}`), testSecret, time.Now()); w.Code != 400 {
		t.Fatalf("bad id: %d", w.Code)
	}

	// Restart: the registry brings the servers back with the same keys, so the same URLs.
	h.closeAll()
	h2 := newTestHost(t, dir, 2)
	var list []view
	w = call(t, h2, "GET", "/v1/servers", nil, testSecret, time.Now())
	if json.Unmarshal(w.Body.Bytes(), &list) != nil || len(list) != 2 {
		t.Fatalf("list after restart: %s", w.Body)
	}
	found := false
	for _, v := range list {
		found = found || (v.ID == "alice-server-1" && v.URL == a.URL && v.Running)
	}
	if !found {
		t.Fatalf("alice's server did not come back with its URL: %s", w.Body)
	}

	if w := call(t, h2, "DELETE", "/v1/servers/alice-server-1", nil, testSecret, time.Now()); w.Code != 204 {
		t.Fatalf("delete: %d", w.Code)
	}
	if _, err := os.Stat(filepath.Join(dir, "srv", "alice-server-1")); !os.IsNotExist(err) {
		t.Fatal("deleted server's data is still there")
	}
	w = call(t, h2, "GET", "/v1/servers", nil, testSecret, time.Now().Add(time.Second))
	if json.Unmarshal(w.Body.Bytes(), &list) != nil || len(list) != 1 {
		t.Fatalf("list after delete: %s", w.Body)
	}
	_ = http.StatusOK
}
