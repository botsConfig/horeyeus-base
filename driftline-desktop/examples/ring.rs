//! Test helper: logs in as <caller> and rings <callee> for a few seconds, then hangs up.
//!   cargo run --example ring -- <goudp-url> <state-dir> <caller> <callee> [video]
use driftline::call::{self, Signal};
use driftline::chat::Client;
use driftline::{net, store, wire};
use std::time::{Duration, Instant};

fn main() {
    let a: Vec<String> = std::env::args().collect();
    let (t, _) = wire::parse_url(&a[1]).unwrap();
    let seed = store::identity(&std::path::PathBuf::from(&a[2]), &t.fp).unwrap();
    let (me, them, video) = (a[3].clone(), a[4].clone(), a.get(5).is_some());
    let mut c = Client::new(&seed).unwrap();
    let (tx, rx) = std::sync::mpsc::channel();
    let n = net::start(t, None, move |e| {
        let _ = tx.send(e);
    });
    let id = call::new_id();
    let (mut sent, start) = (None::<Instant>, Instant::now());
    while start.elapsed() < Duration::from_secs(60) {
        while let Ok(e) = rx.try_recv() {
            match e {
                net::Event::Connected { .. } => c.connect(),
                net::Event::Msg(b) => c.handle(&b),
                _ => {}
            }
        }
        if c.need_name {
            c.need_name = false;
            c.register(&me).unwrap();
        }
        let online = c.users.get(&them).is_some_and(|u| u.online);
        if sent.is_none() && c.can_call() && online {
            let s = Signal { id: id.clone(), op: "invite".into(), video, key: Some(call::new_key()), ..Default::default() };
            let b = call::seal_signal(c.identity(), &c.peer_key(&them).unwrap(), &me, &them, s).unwrap();
            c.send_signal(&them, b);
            sent = Some(Instant::now());
            println!("ringing {them}");
        }
        for (from, b) in std::mem::take(&mut c.signals) {
            if let Ok(s) = call::open_signal(c.identity(), &c.peer_key(&from).unwrap(), &from, &me, &b) {
                println!("got {} from {from}", s.op);
            }
        }
        if sent.is_some_and(|t| t.elapsed() > Duration::from_secs(12)) {
            let s = Signal { id: id.clone(), op: "hangup".into(), ..Default::default() };
            let b = call::seal_signal(c.identity(), &c.peer_key(&them).unwrap(), &me, &them, s).unwrap();
            c.send_signal(&them, b);
            for m in c.out.drain(..) {
                n.send(m);
            }
            std::thread::sleep(Duration::from_millis(300));
            println!("hung up");
            return;
        }
        for m in c.out.drain(..) {
            n.send(m);
        }
        std::thread::sleep(Duration::from_millis(30));
    }
}
