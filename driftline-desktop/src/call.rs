//! Call layer, byte-compatible with goweb/udpchat/internal/call (spec: design/CALLS.md).

use crate::e2e::Identity;
use aes_gcm::aead::{Aead, KeyInit, Payload};
use aes_gcm::{Aes256Gcm, Nonce};
use base64::engine::general_purpose::URL_SAFE_NO_PAD;
use base64::Engine;
use rand::RngCore;
use serde::{Deserialize, Serialize};

pub const ROOM: &str = "#call";
pub const DATAGRAM_CALL: u8 = 0x01;
pub const MAX_DATAGRAM: usize = 1150;
pub const KIND_AUDIO: u8 = 1;
pub const KIND_VIDEO: u8 = 2;
pub const AUDIO_RATE: u32 = 16000;
pub const AUDIO_FRAME: usize = 320;
pub const VIDEO_FRAGMENT: usize = 900;
pub const MAX_FRAGMENTS: usize = 64;
const MEDIA_AD: &[u8] = b"goudp media v1";

mod b64opt {
    use base64::engine::general_purpose::STANDARD;
    use base64::Engine;
    use serde::{Deserialize, Deserializer, Serializer};
    pub fn serialize<S: Serializer>(v: &Option<Vec<u8>>, s: S) -> Result<S::Ok, S::Error> {
        match v {
            Some(b) => s.serialize_str(&STANDARD.encode(b)),
            None => s.serialize_none(),
        }
    }
    pub fn deserialize<'de, D: Deserializer<'de>>(d: D) -> Result<Option<Vec<u8>>, D::Error> {
        Option::<String>::deserialize(d)?
            .map(|s| STANDARD.decode(s).map_err(serde::de::Error::custom))
            .transpose()
    }
}

fn is_false(b: &bool) -> bool {
    !*b
}

#[derive(Serialize, Deserialize, Clone, Debug, Default)]
pub struct Signal {
    pub v: i32,
    pub id: String,
    pub op: String,
    #[serde(default, skip_serializing_if = "is_false")]
    pub video: bool,
    #[serde(default, with = "b64opt", skip_serializing_if = "Option::is_none")]
    pub key: Option<Vec<u8>>,
    #[serde(default)]
    pub ts: i64,
}

pub fn new_id() -> String {
    let mut b = [0u8; 16];
    rand::thread_rng().fill_bytes(&mut b);
    URL_SAFE_NO_PAD.encode(b)
}

pub fn new_key() -> Vec<u8> {
    let mut b = vec![0u8; 32];
    rand::thread_rng().fill_bytes(&mut b);
    b
}

pub fn seal_signal(id: &Identity, peer: &[u8], from: &str, to: &str, mut s: Signal) -> Result<Vec<u8>, String> {
    s.v = 1;
    id.seal(peer, from, to, ROOM, &serde_json::to_vec(&s).map_err(|e| e.to_string())?)
}

pub fn open_signal(id: &Identity, peer: &[u8], from: &str, to: &str, sealed: &[u8]) -> Result<Signal, String> {
    let plain = id.open(peer, from, to, ROOM, sealed)?;
    let s: Signal = serde_json::from_slice(&plain).map_err(|_| "bad signal")?;
    if s.v != 1 || s.id.is_empty() || s.key.as_ref().is_some_and(|k| k.len() != 32) {
        return Err("bad signal".into());
    }
    Ok(s)
}

pub fn tag(id: &str) -> Option<[u8; 4]> {
    let raw = URL_SAFE_NO_PAD.decode(id).ok().filter(|r| r.len() == 16)?;
    Some([raw[0], raw[1], raw[2], raw[3]])
}

/// One direction of a call.
pub struct Media {
    tag: [u8; 4],
    aead: Aes256Gcm,
}

impl Media {
    pub fn new(id: &str, key: &[u8]) -> Option<Media> {
        Some(Media { tag: tag(id)?, aead: Aes256Gcm::new_from_slice(key).ok()? })
    }

    pub fn seal(&self, seq: u64, plain: &[u8]) -> Vec<u8> {
        let mut nonce = [0u8; 12];
        nonce[..4].copy_from_slice(&self.tag);
        nonce[4..].copy_from_slice(&seq.to_be_bytes());
        let ct = self.aead.encrypt(Nonce::from_slice(&nonce), Payload { msg: plain, aad: MEDIA_AD }).expect("aes-gcm");
        let mut out = nonce.to_vec();
        out.extend(ct);
        out
    }

    pub fn open(&self, p: &[u8]) -> Option<(u64, Vec<u8>)> {
        if p.len() < 28 || p[..4] != self.tag {
            return None;
        }
        let plain = self.aead.decrypt(Nonce::from_slice(&p[..12]), Payload { msg: &p[12..], aad: MEDIA_AD }).ok()?;
        Some((u64::from_be_bytes(p[4..12].try_into().unwrap()), plain))
    }
}

pub fn datagram(name: &str, payload: &[u8]) -> Vec<u8> {
    let mut out = vec![DATAGRAM_CALL, name.len() as u8];
    out.extend_from_slice(name.as_bytes());
    out.extend_from_slice(payload);
    out
}

pub fn parse_datagram(b: &[u8]) -> Option<(String, &[u8])> {
    if b.len() < 3 || b[0] != DATAGRAM_CALL || b[1] == 0 || 2 + b[1] as usize >= b.len() {
        return None;
    }
    let n = b[1] as usize;
    Some((String::from_utf8(b[2..2 + n].to_vec()).ok()?, &b[2 + n..]))
}

pub fn audio_packet(index: u32, ulaw: &[u8]) -> Vec<u8> {
    let mut out = vec![KIND_AUDIO];
    out.extend_from_slice(&index.to_be_bytes());
    out.extend_from_slice(ulaw);
    out
}

pub fn video_packets(frame: u32, w: u16, h: u16, jpeg: &[u8]) -> Vec<Vec<u8>> {
    let n = jpeg.len().div_ceil(VIDEO_FRAGMENT);
    if n == 0 || n > MAX_FRAGMENTS {
        return vec![];
    }
    jpeg.chunks(VIDEO_FRAGMENT)
        .enumerate()
        .map(|(i, c)| {
            let mut p = vec![KIND_VIDEO];
            p.extend_from_slice(&frame.to_be_bytes());
            p.push(i as u8);
            p.push(n as u8);
            p.extend_from_slice(&w.to_be_bytes());
            p.extend_from_slice(&h.to_be_bytes());
            p.extend_from_slice(c);
            p
        })
        .collect()
}

/// G.711 mu-law.
pub fn linear_to_ulaw(s: i16) -> u8 {
    const BIAS: i32 = 0x84;
    const CLIP: i32 = 32635;
    let mut v = s as i32;
    let sign = if v < 0 {
        v = -v;
        0x80
    } else {
        0
    };
    v = v.min(CLIP) + BIAS;
    let mut exp = 7;
    let mut mask = 0x4000;
    while v & mask == 0 && exp > 0 {
        exp -= 1;
        mask >>= 1;
    }
    let mant = (v >> (exp + 3)) & 0x0f;
    !((sign | exp << 4 | mant) as u8)
}

pub fn ulaw_to_linear(u: u8) -> i16 {
    let u = !u;
    let t = (((u & 0x0f) as i32) << 3) + 0x84;
    let t = t << ((u & 0x70) >> 4);
    if u & 0x80 != 0 { (0x84 - t) as i16 } else { (t - 0x84) as i16 }
}

/// Reassembles video frames from fragments; keeps only frames newer than the last shown.
#[derive(Default)]
pub struct VideoAssembler {
    frame: u32,
    parts: Vec<Option<Vec<u8>>>,
    shown: Option<u32>,
}

impl VideoAssembler {
    /// Returns (width, height, jpeg) when a frame is complete.
    pub fn push(&mut self, p: &[u8]) -> Option<(u16, u16, Vec<u8>)> {
        if p.len() < 12 || p[0] != KIND_VIDEO {
            return None;
        }
        let frame = u32::from_be_bytes(p[1..5].try_into().unwrap());
        let (i, n) = (p[5] as usize, p[6] as usize);
        if n == 0 || n > MAX_FRAGMENTS || i >= n || self.shown.is_some_and(|s| frame <= s && s - frame < 1 << 30) {
            return None;
        }
        if frame != self.frame || self.parts.len() != n {
            if self.parts.iter().any(Option::is_some) && frame < self.frame && self.frame - frame < 1 << 30 {
                return None; // late fragment of an older frame
            }
            self.frame = frame;
            self.parts = vec![None; n];
        }
        self.parts[i] = Some(p[11..].to_vec());
        if self.parts.iter().all(Option::is_some) {
            let w = u16::from_be_bytes([p[7], p[8]]);
            let h = u16::from_be_bytes([p[9], p[10]]);
            self.shown = Some(frame);
            let jpeg = self.parts.drain(..).flatten().flatten().collect();
            return Some((w, h, jpeg));
        }
        None
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn matches_go_vectors() {
        let m = Media::new("AAECAwQFBgcICQoLDA0ODw", &[0x42; 32]).unwrap();
        let hex: String = m.seal(5, b"hello media").iter().map(|b| format!("{b:02x}")).collect();
        assert_eq!(hex, "00010203000000000000000590c2c2e1545c6afbb45ffdc44ea2c32884a9414591aa9776e342f2");
        assert_eq!((linear_to_ulaw(1000), linear_to_ulaw(-1000), ulaw_to_linear(0xce)), (0xce, 0x4e, 988));
    }

    #[test]
    fn signals_and_video() {
        let a = Identity::from_seed(&[1; 32]).unwrap();
        let b = Identity::from_seed(&[2; 32]).unwrap();
        let s = Signal { id: new_id(), op: "invite".into(), video: true, key: Some(new_key()), ..Default::default() };
        let boxed = seal_signal(&a, &b.public(), "alice", "bob", s).unwrap();
        assert_eq!(open_signal(&b, &a.public(), "alice", "bob", &boxed).unwrap().op, "invite");
        assert!(b.open(&a.public(), "alice", "bob", "", &boxed).is_err());
        let jpeg: Vec<u8> = (0..2500).map(|i| i as u8).collect();
        let mut asm = VideoAssembler::default();
        let pk = video_packets(9, 320, 240, &jpeg);
        assert_eq!(pk.len(), 3);
        assert!(asm.push(&pk[2]).is_none() && asm.push(&pk[0]).is_none());
        assert_eq!(asm.push(&pk[1]).unwrap().2, jpeg);
        assert!(asm.push(&pk[1]).is_none(), "old frame dropped");
    }
}
