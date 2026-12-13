// chatd ships app.wasm to clients and relays their messages over QUIC.
package main

import (
	"flag"
	"fmt"
	"log"
	"os"
	"os/signal"
	"syscall"

	"horeyeus/udpchat/internal/server"
)

func main() {
	listen := flag.String("listen", "127.0.0.1:4433", "UDP host:port to listen on; the host is printed in the URL")
	app := flag.String("app", "app.wasm", "the chat app to ship to clients")
	data := flag.String("data", "", "directory for the server key and usernames (required)")
	flag.Parse()
	if *data == "" || flag.NArg() != 0 {
		flag.Usage()
		os.Exit(2)
	}
	s, err := server.Start(server.Config{Listen: *listen, AppPath: *app, DataDir: *data})
	if err != nil {
		log.Fatal(err)
	}
	fmt.Println(s.URL)
	stop := make(chan os.Signal, 1)
	signal.Notify(stop, os.Interrupt, syscall.SIGTERM)
	<-stop
	s.Close()
}
