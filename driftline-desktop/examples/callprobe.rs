//! Call protocol probe without devices: two clients in one process place a call through a real
//! chatd, exchange audio and a fragmented video frame as encrypted QUIC datagrams, and hang up.
//!   cargo run --example callprobe -- <goudp-url> <state-dir>

use driftline::call::{self, Media, Signal, VideoAssembler};
use driftline::chat::Client;
use driftline::{net, store, wire};
use std::sync::mpsc;
use std::time::{Duration, Instant};

struct Side {
    c: Client,
    n: net::Net,
    rx: mpsc::Receiver<net::Event>,
    dg: Vec<Vec<u8>>,
}

fn side(url: &str, dir: &std::path::Path, name: &str) -> Side {
    let (t, _) = wire::parse_url(url).unwrap();
    let seed = store::identity(&dir.join(name), &t.fp).unwrap();
    let (tx, rx) = mpsc::channel();
    let n = net::start(t, None, move |e| {
        let _ = tx.send(e);
    });
    Side { c: Client::new(&seed).unwrap(), n, rx, dg: vec![] }
}

fn step(s: &mut Side, name: &str) {
    while let Ok(e) = s.rx.try_recv() {
        match e {
            net::Event::Connected { .. } => s.c.connect(),
            net::Event::Msg(b) => s.c.handle(&b),
            net::Event::Datagram(b) => s.dg.push(b),
            net::Event::Disconnected { reason, .. } => println!("{name}: disconnected {reason}"),
            net::Event::Fatal(e) => panic!("{e}"),
        }
    }
    if s.c.need_name {
        s.c.need_name = false;
        s.c.register(name).unwrap();
    }
    for m in s.c.out.drain(..) {
        s.n.send(m);
    }
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let dir = std::path::PathBuf::from(&a[2]);
    let (mut al, mut bo) = (side(&a[1], &dir, "alice"), side(&a[1], &dir, "bob"));
    let deadline = Instant::now() + Duration::from_secs(30);
    let wait = |al: &mut Side, bo: &mut Side, what: &str, cond: &dyn Fn(&Side, &Side) -> bool| {
        while !cond(al, bo) {
            if Instant::now() > deadline {
                eprintln!("FAIL waiting for {what}");
                std::process::exit(1);
            }
            step(al, "alice");
            step(bo, "bob");
            std::thread::sleep(Duration::from_millis(20));
        }
        println!("ok: {what}");
    };
    wait(&mut al, &mut bo, "both online with call1", &|a, b| {
        a.c.can_call() && b.c.can_call() && a.c.users.get("bob").is_some_and(|u| u.online) && b.c.users.contains_key("alice")
    });

    // alice invites
    let id = call::new_id();
    let ka = call::new_key();
    let inv = Signal { id: id.clone(), op: "invite".into(), video: true, key: Some(ka.clone()), ..Default::default() };
    let boxed = call::seal_signal(al.c.identity(), &al.c.peer_key("bob").unwrap(), "alice", "bob", inv).unwrap();
    al.c.send_signal("bob", boxed);
    wait(&mut al, &mut bo, "bob gets the invite", &|_, b| !b.c.signals.is_empty());
    let (from, sealed) = bo.c.signals.remove(0);
    let got = call::open_signal(bo.c.identity(), &bo.c.peer_key(&from).unwrap(), &from, "bob", &sealed).unwrap();
    assert_eq!((got.op.as_str(), got.id.as_str(), got.video), ("invite", id.as_str(), true));

    // bob accepts with his key
    let kb = call::new_key();
    let acc = Signal { id: id.clone(), op: "accept".into(), key: Some(kb.clone()), ..Default::default() };
    let boxed = call::seal_signal(bo.c.identity(), &bo.c.peer_key("alice").unwrap(), "bob", "alice", acc).unwrap();
    bo.c.send_signal("alice", boxed);
    wait(&mut al, &mut bo, "alice gets the accept", &|a, _| !a.c.signals.is_empty());
    let (_, sealed) = al.c.signals.remove(0);
    let acc = call::open_signal(al.c.identity(), &al.c.peer_key("bob").unwrap(), "bob", "alice", &sealed).unwrap();
    assert_eq!(acc.key.as_deref(), Some(&kb[..]));

    // alice -> bob: 1 s of audio
    let (a_send, b_recv) = (Media::new(&id, &ka).unwrap(), Media::new(&id, &ka).unwrap());
    let atx = al.n.datagrams();
    for i in 0..50u32 {
        let p = call::audio_packet(i * 320, &[0x7f; 320]);
        atx.send(call::datagram("bob", &a_send.seal(i as u64 + 1, &p)));
        std::thread::sleep(Duration::from_millis(20));
        step(&mut al, "alice");
        step(&mut bo, "bob");
    }
    std::thread::sleep(Duration::from_millis(300));
    step(&mut bo, "bob");
    let audio = bo.dg.drain(..).filter_map(|d| {
        let (from, p) = call::parse_datagram(&d)?;
        (from == "alice").then(|| b_recv.open(p)).flatten()
    }).filter(|(_, pl)| pl[0] == call::KIND_AUDIO).count();
    println!("ok: bob decrypted {audio}/50 audio packets");
    assert!(audio >= 45, "too much audio lost on loopback");

    // bob -> alice: one 6 KB video frame in fragments
    let (b_send, a_recv) = (Media::new(&id, &kb).unwrap(), Media::new(&id, &kb).unwrap());
    let jpeg: Vec<u8> = (0..6000u32).map(|i| (i * 7) as u8).collect();
    let btx = bo.n.datagrams();
    for (i, p) in call::video_packets(1, 320, 240, &jpeg).iter().enumerate() {
        btx.send(call::datagram("alice", &b_send.seal(i as u64 + 1, p)));
    }
    let mut asm = VideoAssembler::default();
    let mut frame = None;
    let t = Instant::now();
    while frame.is_none() && t.elapsed() < Duration::from_secs(3) {
        step(&mut al, "alice");
        for d in al.dg.drain(..) {
            if let Some((_, p)) = call::parse_datagram(&d) {
                if let Some((_, pl)) = a_recv.open(p) {
                    frame = frame.or(asm.push(&pl));
                }
            }
        }
        std::thread::sleep(Duration::from_millis(10));
    }
    assert_eq!(frame.expect("video frame arrived").2, jpeg);
    println!("ok: alice reassembled bob's video frame");

    // A wrong key cannot read it.
    let other = Media::new(&id, &call::new_key()).unwrap();
    assert!(other.open(&b_send.seal(99, b"x")).is_none());

    // bob hangs up while alice is gone: offline signals come back as errors.
    drop(al);
    wait(&mut Side { ..side(&a[1], &dir, "carol") }, &mut bo, "bob sees alice offline", &|_, b| {
        b.c.users.get("alice").is_some_and(|u| !u.online)
    });
    let hang = Signal { id, op: "hangup".into(), ..Default::default() };
    let boxed = call::seal_signal(bo.c.identity(), &bo.c.peer_key("alice").unwrap(), "bob", "alice", hang).unwrap();
    bo.c.send_signal("alice", boxed);
    let t = Instant::now();
    while bo.c.offline.is_empty() && t.elapsed() < Duration::from_secs(5) {
        step(&mut bo, "bob");
        std::thread::sleep(Duration::from_millis(20));
    }
    assert_eq!(bo.c.offline, vec!["alice".to_string()]);
    println!("ok: signal to an offline user is refused, not queued");
    println!("PASS");
}
