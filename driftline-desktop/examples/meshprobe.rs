//! Mesh end to end without servers: two embedded mesh nodes (real driftline-node processes), two
//! app clients speaking the chat protocol to them. Alice adds Bob by link, they chat, Bob calls.
//!   cargo run --release --example meshprobe -- <work-dir>
use driftline::chat::{ChatId, Client};
use driftline::{meshnode, net, store, wire};
use std::time::{Duration, Instant};

struct Side {
    c: Client,
    n: net::Net,
    rx: std::sync::mpsc::Receiver<net::Event>,
    _node: meshnode::MeshNode,
}

fn side(dir: &std::path::Path, name: &str, port: u16, boot: Option<u16>) -> Side {
    unsafe {
        std::env::set_var("DRIFTLINE_MESH_LISTEN", format!("127.0.0.1:{port}"));
        match boot {
            Some(b) => std::env::set_var("DRIFTLINE_BOOTSTRAP", format!("127.0.0.1:{b}")),
            None => std::env::remove_var("DRIFTLINE_BOOTSTRAP"),
        }
    }
    let node = meshnode::start(dir, name, || {}).expect("node starts");
    println!("{name}: node {} at {}", &node.id[..12], node.url);
    let (t, _) = wire::parse_url(&node.url).unwrap();
    let seed = store::identity(dir, &t.fp).unwrap();
    let (tx, rx) = std::sync::mpsc::channel();
    let n = net::start(t, None, move |e| {
        let _ = tx.send(e);
    });
    Side { c: Client::new(&seed).unwrap(), n, rx, _node: node }
}

fn step(s: &mut Side) {
    while let Ok(e) = s.rx.try_recv() {
        match e {
            net::Event::Connected { .. } => s.c.connect(),
            net::Event::Msg(b) => s.c.handle(&b),
            net::Event::Fatal(e) => panic!("{e}"),
            _ => {}
        }
    }
    for m in s.c.out.drain(..) {
        s.n.send(m);
    }
}

fn main() {
    let w = std::path::PathBuf::from(std::env::args().nth(1).expect("work dir"));
    let mut a = side(&w.join("alice"), "Alice", 47611, None);
    let mut b = side(&w.join("bob"), "Bob", 47612, Some(47611));
    let deadline = Instant::now() + Duration::from_secs(60);
    let mut wait = |a: &mut Side, b: &mut Side, what: &str, f: &dyn Fn(&Side, &Side) -> bool| {
        while !f(a, b) {
            assert!(Instant::now() < deadline, "FAIL waiting for {what}");
            step(a);
            step(b);
            std::thread::sleep(Duration::from_millis(30));
        }
        println!("ok: {what}");
    };
    wait(&mut a, &mut b, "both logged in to their nodes, mesh mode", &|a, b| a.c.ready && b.c.ready && a.c.mesh() && b.c.mesh());
    let bob_link = b.c.link.clone();
    println!("bob's link: {bob_link}");
    a.c.add_contact(&bob_link, "");
    let bob = b.c.name.clone();
    let alice = a.c.name.clone();
    wait(&mut a, &mut b, "alice resolved bob (key + display name)", &|a, _| {
        a.c.users.contains_key(&bob) && a.c.label(&bob).starts_with("Bob")
    });
    a.c.send_text(&ChatId::dm(&bob), "hello over the mesh").unwrap();
    wait(&mut a, &mut b, "bob reads it, end-to-end", &|_, b| {
        b.c.chats.get(&ChatId::dm(&alice)).is_some_and(|ch| ch.messages.iter().any(|m| m.text == "hello over the mesh"))
    });
    wait(&mut a, &mut b, "alice got the ack", &|a, _| a.c.chats[&ChatId::dm(&bob)].messages[0].pending == 0);
    b.c.send_text(&ChatId::dm(&alice), "and back").unwrap();
    wait(&mut a, &mut b, "alice reads the reply", &|a, _| {
        a.c.chats[&ChatId::dm(&bob)].messages.iter().any(|m| m.text == "and back")
    });
    // A call invite travels live.
    let s = driftline::call::Signal { id: driftline::call::new_id(), op: "invite".into(), key: Some(driftline::call::new_key()), ..Default::default() };
    let boxed = driftline::call::seal_signal(b.c.identity(), &b.c.peer_key(&alice).unwrap(), &bob, &alice, s).unwrap();
    b.c.send_signal(&alice, boxed);
    wait(&mut a, &mut b, "alice gets bob's call invite", &|a, _| !a.c.signals.is_empty());
    println!("PASS");
}
