//! The protocol between client and server and the client's state.
//! A port of goweb/udpchat/internal/chat (client.go, pins.go, proto.go).

use crate::e2e::{safety_number, Identity};
use base64::engine::general_purpose::{STANDARD, STANDARD_NO_PAD};
use base64::Engine;
use rand::Rng;
use serde::{Deserialize, Serialize};
use std::collections::{BTreeMap, HashMap, HashSet};

pub const MAX_TEXT: usize = 4096;
pub const MAX_DATA: usize = 1 << 20;

/// Go encodes []byte as padded standard base64 in JSON.
mod b64 {
    use super::*;
    use serde::{Deserializer, Serializer};
    pub fn serialize<S: Serializer>(v: &Option<Vec<u8>>, s: S) -> Result<S::Ok, S::Error> {
        match v {
            Some(b) => s.serialize_str(&STANDARD.encode(b)),
            None => s.serialize_none(),
        }
    }
    pub fn deserialize<'de, D: Deserializer<'de>>(d: D) -> Result<Option<Vec<u8>>, D::Error> {
        let s: Option<String> = Option::deserialize(d)?;
        match s {
            None => Ok(None),
            Some(s) => STANDARD.decode(s).map(Some).map_err(serde::de::Error::custom),
        }
    }
}

fn empty(s: &str) -> bool {
    s.is_empty()
}
fn zero(v: &u64) -> bool {
    *v == 0
}

/// Every message between app and server, sent as JSON.
#[derive(Serialize, Deserialize, Default, Debug, Clone)]
pub struct Msg {
    pub t: String,
    #[serde(default, skip_serializing_if = "empty")]
    pub name: String,
    #[serde(rename = "pub", default, with = "b64", skip_serializing_if = "Option::is_none")]
    pub pub_: Option<Vec<u8>>,
    #[serde(default, with = "b64", skip_serializing_if = "Option::is_none")]
    pub eph: Option<Vec<u8>>,
    #[serde(default, with = "b64", skip_serializing_if = "Option::is_none")]
    pub nonce: Option<Vec<u8>>,
    #[serde(default, with = "b64", skip_serializing_if = "Option::is_none")]
    pub mac: Option<Vec<u8>>,
    #[serde(default, skip_serializing_if = "empty")]
    pub room: String,
    #[serde(default, skip_serializing_if = "empty")]
    pub id: String,
    #[serde(default, skip_serializing_if = "empty")]
    pub from: String,
    #[serde(default, skip_serializing_if = "empty")]
    pub to: String,
    #[serde(default, with = "b64", skip_serializing_if = "Option::is_none", rename = "box")]
    pub box_: Option<Vec<u8>>,
    #[serde(default, skip_serializing_if = "zero")]
    pub seq: u64,
    #[serde(default, skip_serializing_if = "empty")]
    pub code: String,
    #[serde(default, skip_serializing_if = "empty")]
    pub text: String,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub users: Vec<UserInfo>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub members: Vec<String>,
    #[serde(default, skip_serializing_if = "Vec::is_empty")]
    pub caps: Vec<String>,
}

impl Msg {
    fn to_json(&self) -> Vec<u8> {
        serde_json::to_vec(self).expect("serializable")
    }
    fn from_json(raw: &[u8]) -> Option<Msg> {
        serde_json::from_slice(raw).ok()
    }
}

#[derive(Serialize, Deserialize, Default, Debug, Clone)]
pub struct UserInfo {
    pub name: String,
    #[serde(rename = "pub", default, with = "b64")]
    pub pub_: Option<Vec<u8>>,
    #[serde(default)]
    pub online: bool,
}

pub fn valid_name(s: &str) -> bool {
    (1..=32).contains(&s.len())
        && s.bytes().all(|c| c.is_ascii_lowercase() || c.is_ascii_digit() || b"_.-".contains(&c))
}

#[derive(Clone, PartialEq, Eq, Hash, PartialOrd, Ord, Debug)]
pub struct ChatId {
    pub room: bool,
    pub name: String,
}

impl ChatId {
    pub fn dm(n: &str) -> Self {
        ChatId { room: false, name: n.into() }
    }
    pub fn room(n: &str) -> Self {
        ChatId { room: true, name: n.into() }
    }
}

pub struct User {
    pub name: String,
    pub pub_: Vec<u8>, // the trusted key: pinned on first sight
    pub online: bool,
    pub verified: bool,
    /// The server announced another key, new_pub. Nothing is sent to or
    /// accepted from such a contact until accept_key.
    pub key_changed: bool,
    pub new_pub: Option<Vec<u8>>,
}

pub struct Message {
    pub from: String,
    pub text: String,
    pub time: i64, // unix seconds
    pub mine: bool,
    pub warning: bool,
    pub pending: i32, // recipients the server has not accepted it for yet
    pub failed: bool,
    id: String,
    room: String,
    failed_to: Vec<String>,
}

impl Message {
    fn system(text: String) -> Self {
        Message {
            from: String::new(),
            text,
            time: now(),
            mine: false,
            warning: true,
            pending: 0,
            failed: false,
            id: String::new(),
            room: String::new(),
            failed_to: vec![],
        }
    }
}

#[derive(Default)]
pub struct Chat {
    pub messages: Vec<Message>,
    pub unread: usize,
}

#[derive(Serialize, Deserialize)]
struct Body {
    id: String,
    ts: i64,
    text: String,
}

struct Pending {
    msg: Msg,
    chat: ChatId,
    idx: usize, // index of the note in its chat
}

#[derive(Clone)]
struct Pin {
    pub_: Vec<u8>,
    verified: bool,
}

#[derive(Serialize, Deserialize)]
struct Store {
    v: i32,
    pins: BTreeMap<String, String>,
}

fn now() -> i64 {
    std::time::SystemTime::now()
        .duration_since(std::time::UNIX_EPOCH)
        .map(|d| d.as_secs() as i64)
        .unwrap_or(0)
}

fn rand_id() -> String {
    const A: &[u8] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    let mut r = rand::thread_rng();
    (0..26).map(|_| A[r.gen_range(0..32)] as char).collect()
}

/// The client state. `out` collects frames for the network; `save` holds a
/// blob to persist when contact keys change.
pub struct Client {
    pub name: String,
    pub connected: bool,
    pub ready: bool,
    pub need_name: bool,
    pub notice: String,
    pub users: BTreeMap<String, User>,
    pub rooms: BTreeMap<String, Vec<String>>,
    pub chats: HashMap<ChatId, Chat>,
    pub current: Option<ChatId>,
    pub store_warning: String,
    pub elsewhere: bool,
    pub out: Vec<Vec<u8>>,
    pub save: Option<Vec<u8>>,
    /// What the server supports beyond chat ("call1").
    pub caps: Vec<String>,
    /// Call signals received: (from, sealed box), for the call layer.
    pub signals: Vec<(String, Vec<u8>)>,
    /// Names a signal could not reach because they are offline.
    pub offline: Vec<String>,
    /// Mesh (no server): display names by username, and our contact link.
    pub display: HashMap<String, String>,
    pub link: String,

    id: Identity,
    want: String,
    joined: HashSet<String>,
    outbox: Vec<Pending>,
    seen: HashSet<String>,
    pins: HashMap<String, Pin>,
}

impl Client {
    pub fn new(seed: &[u8]) -> Result<Self, String> {
        Ok(Client {
            name: String::new(),
            connected: false,
            ready: false,
            need_name: false,
            notice: String::new(),
            users: BTreeMap::new(),
            rooms: BTreeMap::new(),
            chats: HashMap::new(),
            current: None,
            store_warning: String::new(),
            elsewhere: false,
            out: vec![],
            save: None,
            caps: vec![],
            signals: vec![],
            offline: vec![],
            display: HashMap::new(),
            link: String::new(),
            id: Identity::from_seed(seed)?,
            want: String::new(),
            joined: HashSet::new(),
            outbox: vec![],
            seen: HashSet::new(),
            pins: HashMap::new(),
        })
    }

    fn put(&mut self, m: Msg) {
        self.out.push(m.to_json());
    }

    fn hello(&mut self) {
        let name = if self.name.is_empty() { self.want.clone() } else { self.name.clone() };
        self.put(Msg { t: "hello".into(), name, pub_: Some(self.id.public().to_vec()), ..Default::default() });
    }

    /// Called at start and every time the link comes back.
    pub fn connect(&mut self) {
        self.connected = true;
        self.ready = false;
        self.elsewhere = false;
        self.hello();
    }

    pub fn disconnect(&mut self, reason: &str) {
        self.connected = false;
        self.ready = false;
        self.notice = format!("disconnected: {reason}");
        for u in self.users.values_mut() {
            u.online = false;
        }
    }

    /// Claims a username for this identity.
    pub fn register(&mut self, name: &str) -> Result<(), String> {
        let name = name.trim().to_lowercase();
        if !valid_name(&name) {
            return Err("use 1-32 of a-z 0-9 _ . -".into());
        }
        self.want = name;
        self.notice.clear();
        self.hello();
        Ok(())
    }

    /// Creates the room if needed and joins it.
    pub fn join(&mut self, room: &str) -> Result<(), String> {
        let room = room.trim().trim_start_matches('#').to_lowercase();
        if !valid_name(&room) {
            return Err("use 1-32 of a-z 0-9 _ . -".into());
        }
        self.joined.insert(room.clone());
        if self.ready {
            self.put(Msg { t: "join".into(), room: room.clone(), ..Default::default() });
        }
        self.open(ChatId::room(&room));
        Ok(())
    }

    pub fn joined(&self, room: &str) -> bool {
        self.joined.contains(room)
    }

    pub fn chat(&mut self, id: &ChatId) -> &mut Chat {
        self.chats.entry(id.clone()).or_default()
    }

    /// Makes a conversation current and clears its unread count.
    pub fn open(&mut self, id: ChatId) {
        self.chat(&id).unread = 0;
        self.current = Some(id);
    }

    /// Safety number for a contact. After a key change it is the number for
    /// the new key, the one to compare before accepting it.
    pub fn safety_number(&self, name: &str) -> String {
        match self.users.get(name) {
            None => String::new(),
            Some(u) => {
                let p = if u.key_changed { u.new_pub.as_deref().unwrap_or(&u.pub_) } else { &u.pub_ };
                safety_number(&self.id.public(), p)
            }
        }
    }

    fn seal(&self, chat: &ChatId, idx: usize, to: &str) -> Result<Pending, String> {
        let note = &self.chats[chat].messages[idx];
        let u = self.users.get(to).ok_or("unknown contact")?;
        let plain = serde_json::to_vec(&Body { id: note.id.clone(), ts: note.time, text: note.text.clone() })
            .map_err(|e| e.to_string())?;
        let sealed = self.id.seal(&u.pub_, &self.name, to, &note.room, &plain)?;
        Ok(Pending {
            msg: Msg {
                t: "send".into(),
                id: note.id.clone(),
                to: to.into(),
                room: note.room.clone(),
                box_: Some(sealed),
                ..Default::default()
            },
            chat: chat.clone(),
            idx,
        })
    }

    /// Sends a failed message again to those who did not get it.
    pub fn retry(&mut self, chat: &ChatId, idx: usize) {
        if !self.ready {
            return;
        }
        let Some(failed) = self.chats.get_mut(chat).and_then(|c| c.messages.get_mut(idx)).map(|m| std::mem::take(&mut m.failed_to)) else {
            return;
        };
        let mut kept = vec![];
        for name in failed {
            let ok = self.users.get(&name).is_some_and(|u| !u.key_changed);
            match ok.then(|| self.seal(chat, idx, &name)) {
                Some(Ok(p)) => {
                    self.chat(chat).messages[idx].pending += 1;
                    self.out.push(p.msg.to_json());
                    self.outbox.push(p);
                }
                _ => kept.push(name),
            }
        }
        let m = &mut self.chat(chat).messages[idx];
        m.failed = !kept.is_empty();
        m.failed_to = kept;
    }

    /// Encrypts text once per recipient and queues it.
    pub fn send_text(&mut self, to: &ChatId, text: &str) -> Result<(), String> {
        if self.name.is_empty() {
            return Err("pick a username first".into());
        }
        if text.is_empty() {
            return Ok(());
        }
        if text.len() > MAX_TEXT {
            return Err("message too long".into());
        }
        let (room, recipients) = if to.room {
            if !self.joined.contains(&to.name) {
                return Err("join the room first".into());
            }
            (to.name.clone(), self.rooms.get(&to.name).cloned().unwrap_or_default())
        } else {
            let u = self.users.get(&to.name).ok_or("unknown contact")?;
            if u.key_changed {
                return Err(format!("refused: the key of {} changed", to.name));
            }
            (String::new(), vec![to.name.clone()])
        };
        let note = Message {
            from: self.name.clone(),
            text: text.into(),
            time: now(),
            mine: true,
            warning: false,
            pending: 0,
            failed: false,
            id: rand_id(),
            room,
            failed_to: vec![],
        };
        let ch = self.chat(to);
        ch.messages.push(note);
        let idx = ch.messages.len() - 1;
        let mut queued = vec![];
        let mut refused = vec![];
        for name in recipients {
            if name == self.name {
                continue;
            }
            if self.users.get(&name).is_none_or(|u| u.key_changed) {
                refused.push(name);
                continue;
            }
            queued.push(self.seal(to, idx, &name)?);
        }
        self.chat(to).messages[idx].pending = queued.len() as i32;
        if !refused.is_empty() {
            let w = Message::system(format!("Not sent to {}: key changed or unknown.", refused.join(", ")));
            self.chat(to).messages.push(w);
        }
        if self.ready {
            for p in &queued {
                self.out.push(p.msg.to_json());
            }
        }
        self.outbox.extend(queued);
        Ok(())
    }

    fn settle(&mut self, id: &str, to: &str, failed: bool) {
        let mut done = vec![];
        self.outbox.retain(|p| {
            if p.msg.id == id && p.msg.to == to {
                done.push((p.chat.clone(), p.idx));
                false
            } else {
                true
            }
        });
        for (chat, idx) in done {
            if let Some(m) = self.chats.get_mut(&chat).and_then(|c| c.messages.get_mut(idx)) {
                m.pending -= 1;
                if failed {
                    m.failed = true;
                    m.failed_to.push(to.into());
                }
            }
        }
    }

    /// Processes one message from the server.
    pub fn handle(&mut self, raw: &[u8]) {
        let Some(m) = Msg::from_json(raw) else { return };
        match m.t.as_str() {
            "challenge" => {
                let name = if self.name.is_empty() { self.want.clone() } else { self.name.clone() };
                let (Some(eph), Some(nonce)) = (&m.eph, &m.nonce) else { return };
                if let Ok(mac) = self.id.prove(&name, eph, nonce) {
                    self.put(Msg { t: "auth".into(), mac: Some(mac), ..Default::default() });
                }
            }
            "signal" => {
                if let Some(b) = m.box_ {
                    self.signals.push((m.from, b));
                }
                return;
            }
            "display" => {
                if valid_name(&m.name) && !m.text.is_empty() {
                    let t: String = m.text.chars().filter(|c| !c.is_control()).take(64).collect();
                    self.display.insert(m.name, t);
                }
            }
            "welcome" => {
                self.caps = m.caps;
                self.link = if self.caps.iter().any(|c| c == "mesh1") { m.text.clone() } else { String::new() };
                self.name = m.name;
                self.ready = true;
                self.need_name = false;
                self.notice.clear();
                self.rooms.clear();
                for u in self.users.values_mut() {
                    u.online = false;
                }
                let rooms: Vec<String> = self.joined.iter().cloned().collect();
                for room in rooms {
                    self.put(Msg { t: "join".into(), room, ..Default::default() });
                }
                let resend: Vec<Vec<u8>> = self.outbox.iter().map(|p| p.msg.to_json()).collect();
                self.out.extend(resend);
            }
            "users" => {
                let mut dirty = false;
                for i in m.users {
                    dirty |= self.user(i);
                }
                if dirty {
                    self.persist();
                }
            }
            "room" => {
                if let Some(old) = self.rooms.get(&m.room).cloned() {
                    if self.joined.contains(&m.room) {
                        let me = self.name.clone();
                        let ch = self.chat(&ChatId::room(&m.room));
                        for n in &m.members {
                            if *n != me && !old.contains(n) {
                                ch.messages.push(Message::system(format!("{n} joined.")));
                            }
                        }
                    }
                }
                if m.members.contains(&self.name) {
                    self.joined.insert(m.room.clone());
                }
                self.rooms.insert(m.room, m.members);
            }
            "msg" => {
                let seq = m.seq;
                self.receive(m);
                self.put(Msg { t: "got".into(), seq, ..Default::default() });
            }
            "ack" => self.settle(&m.id, &m.to, false),
            "error" if m.code == "offline" && m.id.is_empty() => self.offline.push(m.to),
            "error" => {
                self.settle(&m.id, &m.to, true);
                self.notice = m.text;
                match m.code.as_str() {
                    "noname" => {
                        self.need_name = true;
                        self.notice.clear();
                    }
                    "taken" => {
                        self.need_name = true;
                        self.want.clear();
                    }
                    "replaced" => {
                        self.ready = false;
                        self.elsewhere = true;
                    }
                    _ => {}
                }
            }
            _ => {}
        }
    }

    /// Records what the server says about a contact; reports whether a new key was pinned.
    fn user(&mut self, i: UserInfo) -> bool {
        let Some(ipub) = i.pub_.filter(|p| p.len() == 32) else { return false };
        if !valid_name(&i.name) {
            return false;
        }
        let mut pinned = false;
        if !self.users.contains_key(&i.name) {
            let p = match self.pins.get(&i.name) {
                Some(p) => p.clone(),
                None => {
                    let p = Pin { pub_: ipub.clone(), verified: false };
                    if i.name != self.name {
                        self.pins.insert(i.name.clone(), p.clone());
                        pinned = true;
                    }
                    p
                }
            };
            self.users.insert(
                i.name.clone(),
                User { name: i.name.clone(), pub_: p.pub_, online: false, verified: p.verified, key_changed: false, new_pub: None },
            );
        }
        let u = self.users.get_mut(&i.name).expect("inserted above");
        u.online = i.online;
        if u.pub_ == ipub {
            u.key_changed = false;
            u.new_pub = None;
        } else if u.new_pub.as_deref() != Some(&ipub[..]) {
            u.key_changed = true;
            u.new_pub = Some(ipub);
            self.system(
                &i.name,
                format!("WARNING: the key of {0} changed. Messages to and from this contact are refused until you accept the new key.", i.name),
            );
            // What is still waiting was sealed for the old key.
            let drop: Vec<(String, String)> =
                self.outbox.iter().filter(|p| p.msg.to == i.name).map(|p| (p.msg.id.clone(), p.msg.to.clone())).collect();
            for (id, to) in drop {
                self.settle(&id, &to, true);
            }
        }
        pinned
    }

    fn receive(&mut self, m: Msg) {
        let id = if m.room.is_empty() { ChatId::dm(&m.from) } else { ChatId::room(&m.room) };
        let is_current = self.current.as_ref() == Some(&id);
        let reject = |c: &mut Client, why: &str| {
            let mut w = Message::system(format!("Message from {} rejected: {why}.", m.from));
            w.from = m.from.clone();
            c.add(&id, w, is_current);
        };
        let plain = match self.users.get(&m.from) {
            None => return reject(self, "unknown sender"),
            Some(u) if u.key_changed => return reject(self, "the sender's key changed"),
            Some(u) => self.id.open(&u.pub_, &m.from, &self.name, &m.room, m.box_.as_deref().unwrap_or_default()),
        };
        let Some(b) = plain.ok().and_then(|p| serde_json::from_slice::<Body>(&p).ok()) else {
            return reject(self, "it could not be verified");
        };
        if !self.seen.insert(format!("{}\0{}\0{}", m.from, m.room, b.id)) {
            return;
        }
        let msg = Message {
            from: m.from.clone(),
            text: b.text,
            time: b.ts,
            mine: false,
            warning: false,
            pending: 0,
            failed: false,
            id: b.id,
            room: m.room.clone(),
            failed_to: vec![],
        };
        self.add(&id, msg, is_current);
    }

    fn add(&mut self, id: &ChatId, msg: Message, is_current: bool) {
        let ch = self.chat(id);
        ch.messages.push(msg);
        if !is_current {
            ch.unread += 1;
        }
    }

    fn system(&mut self, name: &str, text: String) {
        self.chat(&ChatId::dm(name)).messages.push(Message::system(text));
    }

    pub fn identity(&self) -> &Identity {
        &self.id
    }

    /// The trusted key of a contact, if calls and messages with them are allowed.
    pub fn peer_key(&self, name: &str) -> Option<Vec<u8>> {
        self.users.get(name).filter(|u| !u.key_changed).map(|u| u.pub_.clone())
    }

    /// Connected to the mesh through the local node instead of a server.
    pub fn mesh(&self) -> bool {
        self.caps.iter().any(|c| c == "mesh1")
    }

    /// The name to show for a user: their display name on the mesh, else the username.
    pub fn label(&self, name: &str) -> String {
        match self.display.get(name) {
            Some(d) if name.starts_with("dl1") => format!("{d} ({})", &name[..9]),
            _ if name == self.name && self.mesh() => "you".into(),
            _ => name.to_string(),
        }
    }

    /// Mesh: adds someone from their link or ID.
    pub fn add_contact(&mut self, link: &str, display: &str) {
        self.put(Msg { t: "contact".into(), name: link.trim().into(), text: display.trim().into(), ..Default::default() });
    }

    /// Mesh: adds a contact to a room we are in.
    pub fn invite(&mut self, room: &str, to: &str) {
        self.put(Msg { t: "invite".into(), room: room.into(), to: to.into(), ..Default::default() });
    }

    pub fn can_call(&self) -> bool {
        self.ready && self.caps.iter().any(|c| c == "call1")
    }

    /// Sends a sealed call signal; it reaches `to` only if they are online now.
    pub fn send_signal(&mut self, to: &str, sealed: Vec<u8>) {
        self.put(Msg { t: "signal".into(), to: to.into(), box_: Some(sealed), ..Default::default() });
    }

    /// Adds a line to a conversation (missed calls, call ended...).
    pub fn note(&mut self, name: &str, text: String) {
        let is_current = self.current.as_ref() == Some(&ChatId::dm(name));
        self.add(&ChatId::dm(name), Message::system(text), is_current);
    }

    /// Restores the pins of an earlier run; call before connect.
    pub fn load(&mut self, blob: &[u8]) {
        if blob.is_empty() {
            return;
        }
        let parsed = serde_json::from_slice::<Store>(blob).ok().filter(|s| s.v == 1).and_then(|s| {
            let mut pins = HashMap::new();
            for (name, v) in s.pins {
                let (text, verified) = match v.strip_suffix('!') {
                    Some(t) => (t.to_string(), true),
                    None => (v, false),
                };
                let p = STANDARD_NO_PAD.decode(text).ok().filter(|p| p.len() == 32)?;
                pins.insert(name, Pin { pub_: p, verified });
            }
            Some(pins)
        });
        match parsed {
            Some(p) => self.pins = p,
            None => self.store_warning = "Saved contact keys are unreadable: compare safety numbers again.".into(),
        }
    }

    fn persist(&mut self) {
        let pins = self
            .pins
            .iter()
            .map(|(n, p)| (n.clone(), STANDARD_NO_PAD.encode(&p.pub_) + if p.verified { "!" } else { "" }))
            .collect();
        let b = serde_json::to_vec(&Store { v: 1, pins }).unwrap_or_default();
        if b.len() > MAX_DATA {
            self.store_warning = "Too many contacts: their keys are no longer saved.".into();
            return;
        }
        self.save = Some(b);
    }

    /// Records that the user compared the safety number of a contact.
    pub fn verify(&mut self, name: &str) {
        let Some(u) = self.users.get_mut(name).filter(|u| !u.key_changed) else { return };
        u.verified = true;
        let p = Pin { pub_: u.pub_.clone(), verified: true };
        self.pins.insert(name.into(), p);
        self.persist();
    }

    /// Trusts the changed key of a contact from now on.
    pub fn accept_key(&mut self, name: &str) {
        let Some(u) = self.users.get_mut(name).filter(|u| u.key_changed) else { return };
        u.pub_ = u.new_pub.take().unwrap_or_default();
        u.key_changed = false;
        u.verified = false;
        let p = Pin { pub_: u.pub_.clone(), verified: false };
        self.pins.insert(name.into(), p);
        self.system(name, format!("New key accepted for {name}."));
        self.persist();
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Two clients talking through a minimal in-test server.
    #[test]
    fn dm_roundtrip_and_key_change() {
        let mut a = Client::new(&[1; 32]).unwrap();
        let mut b = Client::new(&[2; 32]).unwrap();
        for (c, n) in [(&mut a, "alice"), (&mut b, "bob")] {
            c.connect();
            c.handle(format!(r#"{{"t":"welcome","name":"{n}"}}"#).as_bytes());
        }
        let users = |c: &Client, n: &str| UserInfo { name: n.into(), pub_: Some(c.id.public().to_vec()), online: true };
        let ua = users(&a, "alice");
        let ub = users(&b, "bob");
        let list = Msg { t: "users".into(), users: vec![ua, ub], ..Default::default() }.to_json();
        a.handle(&list);
        b.handle(&list);
        assert!(a.save.is_some());
        a.out.clear();
        a.send_text(&ChatId::dm("bob"), "hello bob").unwrap();
        let sent = Msg::from_json(&a.out.pop().unwrap()).unwrap();
        assert_eq!(sent.t, "send");
        let deliver = Msg { t: "msg".into(), from: "alice".into(), box_: sent.box_.clone(), seq: 3, ..Default::default() };
        b.handle(&deliver.to_json());
        let ch = &b.chats[&ChatId::dm("alice")];
        assert_eq!(ch.messages.last().unwrap().text, "hello bob");
        assert_eq!(ch.unread, 1);
        a.handle(br#"{"t":"ack","id":"x","to":"bob"}"#); // unrelated id: no change
        a.handle(format!(r#"{{"t":"ack","id":"{}","to":"bob"}}"#, sent.id).as_bytes());
        assert_eq!(a.chats[&ChatId::dm("bob")].messages[0].pending, 0);

        // bob gets a new key: alice refuses until she accepts it.
        let c = Client::new(&[3; 32]).unwrap();
        let changed = Msg { t: "users".into(), users: vec![users(&c, "bob")], ..Default::default() }.to_json();
        a.handle(&changed);
        assert!(a.users["bob"].key_changed);
        assert!(a.send_text(&ChatId::dm("bob"), "x").is_err());
        a.accept_key("bob");
        assert!(a.send_text(&ChatId::dm("bob"), "x").is_ok());

        // pins survive a restart
        let mut a2 = Client::new(&[1; 32]).unwrap();
        a2.load(a.save.as_ref().unwrap());
        assert!(a2.store_warning.is_empty());
    }

    #[test]
    fn json_matches_go() {
        let m = Msg { t: "hello".into(), pub_: Some(vec![0xff; 2]), ..Default::default() };
        assert_eq!(String::from_utf8(m.to_json()).unwrap(), r#"{"t":"hello","pub":"//8="}"#);
        let back = Msg::from_json(br#"{"t":"challenge","eph":"AAE=","nonce":"AQ=="}"#).unwrap();
        assert_eq!(back.eph.unwrap(), vec![0, 1]);
    }
}
