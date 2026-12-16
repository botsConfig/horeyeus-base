package main

import "testing"

func TestDialOverride(t *testing.T) {
	cases := []struct {
		addr, override, want string
		ok                   bool
	}{
		{"example.org:4433", "", "example.org:4433", true},
		{"example.org:4433", "203.0.113.5:4433", "203.0.113.5:4433", true},
		{"example.org:4433", "[2001:db8::1]:4433", "[2001:db8::1]:4433", true},
		{"example.org:4433", "203.0.113.5:9999", "", false},
		{"example.org:4433", "evil.org:4433", "", false},
		{"example.org:4433", "203.0.113.5", "", false},
	}
	for _, c := range cases {
		got, err := dialOverride(c.addr, c.override)
		if (err == nil) != c.ok || got != c.want {
			t.Errorf("dialOverride(%q, %q) = %q, %v", c.addr, c.override, got, err)
		}
	}
}

func TestCreateExclusive(t *testing.T) {
	p := t.TempDir() + "/identity-x"
	if err := createExclusive(p, "a\n"); err != nil {
		t.Fatal(err)
	}
	if err := createExclusive(p, "b\n"); err == nil {
		t.Fatal("second create must fail: an identity is never overwritten")
	}
}
