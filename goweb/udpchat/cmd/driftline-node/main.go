// driftline-node runs this device's node of the serverless Driftline mesh (design/MESH.md) and
// serves the chat app as a local goudp:// server, so the app needs no change to use the mesh.
//
//	driftline-node -state <dir> [-client-state <dir>] [-name <display name>] [-listen :47400]
//	               [-bootstrap ip:port,...] [-relay=true] [-app app.wasm]
//
// stdout lines: "URL goudp://127.0.0.1:<port>/<fp>", "ID <node id>", "LINK <contact link>",
// "STATE <mode> <peers>". The node stops when stdin closes.
package main

import (
	"context"
	"crypto/ecdsa"
	"crypto/elliptic"
	"crypto/rand"
	"crypto/sha256"
	"crypto/tls"
	"crypto/x509"
	"encoding/base64"
	"encoding/pem"
	"errors"
	"flag"
	"fmt"
	"io"
	"math/big"
	"os"
	"path/filepath"
	"strings"
	"sync"
	"time"

	"github.com/quic-go/quic-go"

	"horeyeus/udpchat/internal/mesh"
	"horeyeus/udpchat/internal/wire"
)

var outMu sync.Mutex

func emit(parts ...string) {
	outMu.Lock()
	defer outMu.Unlock()
	fmt.Println(strings.Join(parts, " "))
}

func fatal(err error) {
	emit("ERR", err.Error())
	os.Exit(1)
}

func readOrCreate(path string, make func() []byte) ([]byte, error) {
	if b, err := os.ReadFile(path); err == nil {
		return b, nil
	} else if !errors.Is(err, os.ErrNotExist) {
		return nil, err
	}
	b := make()
	f, err := os.OpenFile(path, os.O_WRONLY|os.O_CREATE|os.O_EXCL, 0o600)
	if errors.Is(err, os.ErrExist) {
		return os.ReadFile(path)
	}
	if err != nil {
		return nil, err
	}
	_, err = f.Write(b)
	if cerr := f.Close(); err == nil {
		err = cerr
	}
	return b, err
}

func seed(dir string) ([]byte, error) {
	b, err := readOrCreate(filepath.Join(dir, "mesh-seed"), func() []byte {
		s := make([]byte, 32)
		rand.Read(s)
		return []byte(base64.StdEncoding.EncodeToString(s) + "\n")
	})
	if err != nil {
		return nil, err
	}
	s, err := base64.StdEncoding.DecodeString(strings.TrimSpace(string(b)))
	if err != nil || len(s) != 32 {
		return nil, errors.New("mesh-seed is damaged")
	}
	return s, nil
}

// localCert is the facade's key; it stays the same so the app keeps the same identity file.
func localCert(dir string) (tls.Certificate, string, error) {
	b, err := readOrCreate(filepath.Join(dir, "local-key.pem"), func() []byte {
		k, _ := ecdsa.GenerateKey(elliptic.P256(), rand.Reader)
		der, _ := x509.MarshalECPrivateKey(k)
		return pem.EncodeToMemory(&pem.Block{Type: "EC PRIVATE KEY", Bytes: der})
	})
	if err != nil {
		return tls.Certificate{}, "", err
	}
	blk, _ := pem.Decode(b)
	if blk == nil {
		return tls.Certificate{}, "", errors.New("local-key.pem is damaged")
	}
	k, err := x509.ParseECPrivateKey(blk.Bytes)
	if err != nil {
		return tls.Certificate{}, "", err
	}
	t := &x509.Certificate{SerialNumber: big.NewInt(1), NotBefore: time.Now().Add(-time.Hour), NotAfter: time.Now().AddDate(10, 0, 0),
		KeyUsage: x509.KeyUsageDigitalSignature, ExtKeyUsage: []x509.ExtKeyUsage{x509.ExtKeyUsageServerAuth}}
	der, err := x509.CreateCertificate(rand.Reader, t, t, &k.PublicKey, k)
	if err != nil {
		return tls.Certificate{}, "", err
	}
	spki, _ := x509.MarshalPKIXPublicKey(&k.PublicKey)
	return tls.Certificate{Certificate: [][]byte{der}, PrivateKey: k}, wire.Fingerprint(spki), nil
}

func main() {
	state := flag.String("state", "", "node directory: identity, mailbox, contacts (required)")
	client := flag.String("client-state", "", "the app's state directory: gets the identity file for the local server")
	name := flag.String("name", "", "display name in the directory")
	listen := flag.String("listen", ":47400", "UDP address of the node (another port is used if taken)")
	boot := flag.String("bootstrap", "", "comma-separated ip:port of nodes to start from")
	relay := flag.Bool("relay", true, "relay for unreachable peers when this node is reachable")
	appPath := flag.String("app", "", "app.wasm to serve to apps that ask (browser panel)")
	flag.Parse()
	if *state == "" {
		fatal(errors.New("-state is required"))
	}
	if err := os.MkdirAll(*state, 0o700); err != nil {
		fatal(err)
	}
	s, err := seed(*state)
	if err != nil {
		fatal(err)
	}
	var app []byte
	if *appPath != "" {
		if app, err = os.ReadFile(*appPath); err != nil {
			fatal(err)
		}
	}
	var bootstrap []string
	for _, b := range strings.Split(*boot, ",") {
		if b = strings.TrimSpace(b); b != "" {
			bootstrap = append(bootstrap, b)
		}
	}
	cfg := mesh.Config{Seed: s, Name: *name, Listen: *listen, DataDir: *state, Relay: *relay, Bootstrap: bootstrap,
		LAN: true, NAT: true, Logf: func(f string, a ...any) { fmt.Fprintf(os.Stderr, "node: "+f+"\n", a...) },
		OnState: func(st mesh.State) { emit("STATE", st.Mode, fmt.Sprint(st.Peers)) }}
	node, err := mesh.Start(cfg)
	if err != nil && *listen != ":0" {
		cfg.Listen = ":0"
		node, err = mesh.Start(cfg)
	}
	if err != nil {
		fatal(err)
	}
	defer node.Close()
	facade := mesh.NewFacade(node, *state)

	cert, fp, err := localCert(*state)
	if err != nil {
		fatal(err)
	}
	if *client != "" { // the app's identity for this local server is the node's identity
		if err := os.MkdirAll(*client, 0o700); err == nil {
			p := filepath.Join(*client, "identity-"+fp)
			os.WriteFile(p+".tmp", []byte(base64.StdEncoding.EncodeToString(s)+"\n"), 0o600)
			os.Rename(p+".tmp", p)
		}
	}
	tr, err := quic.ListenAddr("127.0.0.1:0", &tls.Config{MinVersion: tls.VersionTLS13, NextProtos: []string{wire.ALPN},
		Certificates: []tls.Certificate{cert}}, &quic.Config{KeepAlivePeriod: wire.KeepAlive, MaxIdleTimeout: wire.IdleTimeout,
		EnableDatagrams: true, MaxIncomingStreams: 1})
	if err != nil {
		fatal(err)
	}
	go serve(tr, facade, app)
	emit("ID", node.ID.ID.String())
	emit("LINK", node.Link())
	emit("URL", fmt.Sprintf("goudp://%s/%s", tr.Addr(), fp))
	io.Copy(io.Discard, os.Stdin) // the app went away
}

// serve gives one app at a time the chat protocol over local QUIC.
func serve(ln *quic.Listener, f *mesh.Facade, app []byte) {
	for {
		c, err := ln.Accept(context.Background())
		if err != nil {
			return
		}
		go func(c *quic.Conn) {
			defer c.CloseWithError(0, "")
			st, err := c.AcceptStream(context.Background())
			if err != nil {
				return
			}
			var wmu sync.Mutex
			write := func(typ byte, parts ...[]byte) {
				wmu.Lock()
				defer wmu.Unlock()
				wire.WriteFrame(st, typ, parts...)
			}
			typ, _, err := wire.ReadFrame(st, wire.MaxMessage)
			if err != nil {
				return
			}
			if typ == wire.TypeGetApp {
				h := sha256.Sum256(app)
				write(wire.TypeApp, h[:], app)
			}
			f.Attach(func(b []byte) { write(wire.TypeMsg, b) }, func(b []byte) { c.SendDatagram(b) })
			defer f.Detach()
			go func() {
				for {
					b, err := c.ReceiveDatagram(c.Context())
					if err != nil {
						return
					}
					f.DatagramFromApp(b)
				}
			}()
			for {
				typ, b, err := wire.ReadFrame(st, wire.MaxMessage)
				if err != nil {
					return
				}
				if typ == wire.TypeMsg {
					f.FromApp(b)
				}
			}
		}(c)
	}
}
