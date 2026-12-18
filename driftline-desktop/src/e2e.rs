//! End-to-end layer, byte-compatible with goweb/udpchat/internal/e2e:
//! X25519 identity keys, HKDF-SHA256, AES-256-GCM (random 12-byte nonce
//! prepended, as Go's NewGCMWithRandomNonce), safety numbers and the login proof.

use aes_gcm::aead::{Aead, KeyInit, Payload};
use aes_gcm::{Aes256Gcm, Nonce};
use hkdf::Hkdf;
use hmac::{Hmac, Mac};
use rand::RngCore;
use sha2::{Digest, Sha256};
use x25519_dalek::{PublicKey, StaticSecret};

pub const SEED_SIZE: usize = 32;

pub struct Identity {
    secret: StaticSecret,
    public: [u8; 32],
}

fn hkdf32(secret: &[u8], salt: Option<&[u8]>, info: &[u8]) -> [u8; 32] {
    let mut out = [0u8; 32];
    Hkdf::<Sha256>::new(salt, secret)
        .expand(info, &mut out)
        .expect("32 bytes is a valid HKDF length");
    out
}

/// Length-prefixes every field so that no two inputs encode alike.
fn frame(fields: &[&[u8]]) -> Vec<u8> {
    let mut out = Vec::new();
    for f in fields {
        out.extend_from_slice(&(f.len() as u32).to_be_bytes());
        out.extend_from_slice(f);
    }
    out
}

fn ordered<'a>(a: &'a [u8], b: &'a [u8]) -> (&'a [u8], &'a [u8]) {
    if a > b { (b, a) } else { (a, b) }
}

fn additional(from: &str, to: &str, room: &str) -> Vec<u8> {
    frame(&[b"goudp msg v1", from.as_bytes(), to.as_bytes(), room.as_bytes()])
}

impl Identity {
    pub fn from_seed(seed: &[u8]) -> Result<Self, String> {
        if seed.len() != SEED_SIZE {
            return Err("identity seed must be 32 bytes".into());
        }
        let k = hkdf32(seed, None, b"goudp identity v1");
        let secret = StaticSecret::from(k);
        let public = PublicKey::from(&secret).to_bytes();
        Ok(Identity { secret, public })
    }

    pub fn public(&self) -> [u8; 32] {
        self.public
    }

    fn shared(&self, peer: &[u8], salt: Option<&[u8]>, info: &[u8]) -> Result<[u8; 32], String> {
        let peer: [u8; 32] = peer.try_into().map_err(|_| "bad public key")?;
        let s = self.secret.diffie_hellman(&PublicKey::from(peer));
        if !s.was_contributory() {
            return Err("low-order public key".into());
        }
        Ok(hkdf32(s.as_bytes(), salt, info))
    }

    fn aead(&self, peer: &[u8]) -> Result<Aes256Gcm, String> {
        let (a, b) = ordered(&self.public, peer);
        let mut info = b"goudp msg v1".to_vec();
        info.extend(frame(&[a, b]));
        let key = self.shared(peer, None, &info)?;
        Ok(Aes256Gcm::new_from_slice(&key).expect("32-byte key"))
    }

    /// Encrypts plaintext for peer. room is "" for a direct message.
    pub fn seal(&self, peer: &[u8], from: &str, to: &str, room: &str, plain: &[u8]) -> Result<Vec<u8>, String> {
        let g = self.aead(peer)?;
        let mut nonce = [0u8; 12];
        rand::thread_rng().fill_bytes(&mut nonce);
        let aad = additional(from, to, room);
        let ct = g
            .encrypt(Nonce::from_slice(&nonce), Payload { msg: plain, aad: &aad })
            .map_err(|_| "seal failed")?;
        let mut out = nonce.to_vec();
        out.extend(ct);
        Ok(out)
    }

    /// Decrypts a message from peer; from, to and room must match seal.
    pub fn open(&self, peer: &[u8], from: &str, to: &str, room: &str, sealed: &[u8]) -> Result<Vec<u8>, String> {
        if sealed.len() < 12 + 16 {
            return Err("message too short".into());
        }
        let g = self.aead(peer)?;
        let aad = additional(from, to, room);
        g.decrypt(Nonce::from_slice(&sealed[..12]), Payload { msg: &sealed[12..], aad: &aad })
            .map_err(|_| "message could not be verified".into())
    }

    /// Answers the server's login challenge as the owner of this key asking for name.
    pub fn prove(&self, name: &str, eph: &[u8], nonce: &[u8]) -> Result<Vec<u8>, String> {
        let key = self.shared(eph, Some(nonce), b"goudp auth v1")?;
        let mut m = <Hmac<Sha256> as Mac>::new_from_slice(&key).expect("any key length");
        m.update(&frame(&[name.as_bytes(), &self.public, eph, nonce]));
        Ok(m.finalize().into_bytes().to_vec())
    }
}

/// The same for both sides of a conversation: six groups of five digits.
pub fn safety_number(a: &[u8], b: &[u8]) -> String {
    let (a, b) = ordered(a, b);
    let h = Sha256::digest(frame(&[b"goudp safety v1", a, b]));
    (0..6)
        .map(|i| {
            let v = h[i * 5..i * 5 + 5].iter().fold(0u64, |v, &c| v << 8 | c as u64);
            format!("{:05}", v % 100000)
        })
        .collect::<Vec<_>>()
        .join(" ")
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn seal_open_roundtrip_and_binding() {
        let a = Identity::from_seed(&[1; 32]).unwrap();
        let b = Identity::from_seed(&[2; 32]).unwrap();
        let boxed = a.seal(&b.public(), "alice", "bob", "", b"hi").unwrap();
        assert_eq!(b.open(&a.public(), "alice", "bob", "", &boxed).unwrap(), b"hi");
        assert!(b.open(&a.public(), "alice", "bob", "general", &boxed).is_err());
        assert!(b.open(&a.public(), "mallory", "bob", "", &boxed).is_err());
        assert_eq!(safety_number(&a.public(), &b.public()), safety_number(&b.public(), &a.public()));
    }
}
