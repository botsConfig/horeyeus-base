//! Interop probe: logs in as "rusty" and talks to a peer called "gopher"
//! (the Go client in goweb/udpchat), by DM and in room "lobby".
//!   cargo run --example probe -- <goudp-url> <state-dir>

use driftline::chat::{ChatId, Client};
use driftline::{net, store, wire};
use std::sync::mpsc;
use std::time::{Duration, Instant};

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let (target, _) = wire::parse_url(&a[1]).expect("url");
    let dir = std::path::PathBuf::from(&a[2]);
    let seed = store::identity(&dir, &target.fp).expect("identity");
    let mut c = Client::new(&seed).unwrap();
    let (tx, rx) = mpsc::channel();
    let relay = store::relay_addr(&dir);
    println!("relay: {relay:?}");
    let n = net::start(target, relay, move |e| {
        let _ = tx.send(e);
    });
    let deadline = Instant::now() + Duration::from_secs(40);
    let mut step = 0;
    let has = |c: &Client, id: &ChatId, text: &str| {
        c.chats.get(id).is_some_and(|ch| ch.messages.iter().any(|m| m.text == text))
    };
    while Instant::now() < deadline {
        if let Ok(e) = rx.recv_timeout(Duration::from_millis(100)) {
            match e {
                net::Event::Connected { via_relay } => {
                    println!("connected (relay={via_relay})");
                    c.connect()
                }
                net::Event::Disconnected { reason, .. } => println!("disconnected: {reason}"),
                net::Event::Msg(b) => c.handle(&b),
                net::Event::Fatal(e) => panic!("fatal: {e}"),
                net::Event::Datagram(_) => {}
            }
        }
        if c.need_name && step == 0 {
            c.register("rusty").unwrap();
            step = 1;
        }
        let dm = ChatId::dm("gopher");
        let room = ChatId::room("lobby");
        if c.ready && step <= 1 && c.users.contains_key("gopher") {
            println!("logged in as {}, safety with gopher {}", c.name, c.safety_number("gopher"));
            c.send_text(&dm, "ping").unwrap();
            step = 2;
        }
        if step == 2 && has(&c, &dm, "pong: ping") {
            println!("DM ok");
            c.join("lobby").unwrap();
            step = 3;
        }
        if step == 3 && c.rooms.get("lobby").is_some_and(|m| m.iter().any(|n| n == "gopher")) {
            c.send_text(&room, "hi room").unwrap();
            step = 4;
        }
        if step == 4 && has(&c, &room, "room-pong: hi room") {
            let pending: i32 = c.chats.values().flat_map(|ch| &ch.messages).map(|m| m.pending).sum();
            println!("room ok, unacked={pending}");
            if pending == 0 {
                println!("PASS");
                return;
            }
        }
        for m in c.out.drain(..) {
            n.send(m);
        }
    }
    eprintln!("FAIL at step {step}: notice={:?}", c.notice);
    std::process::exit(1);
}
