// chatd ships app.wasm to clients and relays their messages over QUIC.
package main

import (
	"flag"
	"fmt"
	"io"
	"log"
	"net"
	"os"
	"os/signal"
	"syscall"

	"horeyeus/udpchat/internal/relay"
	"horeyeus/udpchat/internal/relayinfo"
	"horeyeus/udpchat/internal/server"
)

func main() {
	listen := flag.String("listen", "127.0.0.1:4433", "UDP host:port to listen on; the host is printed in the URL")
	app := flag.String("app", "app.wasm", "the chat app to ship to clients")
	data := flag.String("data", "", "directory for the server key and usernames (required)")
	public := flag.String("public-host", "", "host to write in the URL instead of the -listen host")
	lan := flag.Bool("lan", false, "listen on every interface and write this machine's LAN address in the URL")
	relayAddr := flag.String("relay", "", "host:port of a HorEYEuS relay: reachable from anywhere through it, no port forwarding; \"auto\" uses the relay horeyeus.com publishes (and -lan while there is none)")
	stdinEOF := flag.Bool("exit-on-stdin-eof", false, "stop when stdin closes (the program that started this server went away)")
	flag.Parse()
	if *data == "" || flag.NArg() != 0 {
		flag.Usage()
		os.Exit(2)
	}
	cfg := server.Config{Listen: *listen, AppPath: *app, DataDir: *data, PublicHost: *public}
	if *relayAddr == "auto" {
		if *relayAddr = relayinfo.Addr(*data); *relayAddr == "" {
			*lan = true
		}
	}
	if *lan && *relayAddr == "" {
		_, port, err := net.SplitHostPort(*listen)
		if err != nil {
			log.Fatal(err)
		}
		ip, err := lanIP()
		if err != nil {
			log.Fatal(err)
		}
		cfg.Listen, cfg.PublicHost = net.JoinHostPort("0.0.0.0", port), ip
	}
	if *relayAddr != "" {
		key, fp, err := server.LoadIdentity(*data)
		if err != nil {
			log.Fatal(err)
		}
		host, _, err := net.SplitHostPort(*relayAddr)
		if err != nil {
			log.Fatal(err)
		}
		ips, err := net.LookupHost(host)
		if err != nil || len(ips) == 0 {
			log.Fatalf("relay %s: %v", host, err)
		}
		tun, err := relay.Register(*relayAddr, key, fp)
		if err != nil {
			log.Fatal(err)
		}
		cfg.PacketConn, cfg.PublicHost, cfg.PublicPort = tun, ips[0], tun.PublicPort()
	}
	s, err := server.Start(cfg)
	if err != nil {
		log.Fatal(err)
	}
	fmt.Println(s.URL)
	stop := make(chan os.Signal, 1)
	signal.Notify(stop, os.Interrupt, syscall.SIGTERM)
	if *stdinEOF {
		go func() {
			io.Copy(io.Discard, os.Stdin)
			stop <- os.Interrupt
		}()
	}
	<-stop
	s.Close()
}

// lanIP is the address this machine uses to reach other networks. Connecting a UDP socket sends nothing.
func lanIP() (string, error) {
	c, err := net.Dial("udp4", "192.0.2.1:9")
	if err != nil {
		return "", err
	}
	defer c.Close()
	return c.LocalAddr().(*net.UDPAddr).IP.String(), nil
}
