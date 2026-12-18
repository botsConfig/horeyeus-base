//! What the server and the client share: limits, framing, the goudp URL and the
//! key fingerprint. Mirrors goweb/udpchat/internal/wire.

use base64::engine::general_purpose::URL_SAFE_NO_PAD;
use base64::Engine;
use sha2::{Digest, Sha256};
use std::time::Duration;
use tokio::io::{AsyncReadExt, AsyncWriteExt};

pub const ALPN: &[u8] = b"goudp/1";
pub const MAX_MESSAGE: usize = 64 << 10;
pub const KEEP_ALIVE: Duration = Duration::from_secs(10);
pub const IDLE_TIMEOUT: Duration = Duration::from_secs(30);
/// QUIC packet size through a relay: payload plus relay header fit any path.
pub const RELAY_PACKET_SIZE: u16 = 1200;

pub const TYPE_HELLO: u8 = b'H';
pub const TYPE_MSG: u8 = b'M';

/// One frame: 4-byte big-endian length (type byte + body), the type, the body.
pub async fn write_frame<W: AsyncWriteExt + Unpin>(w: &mut W, typ: u8, body: &[u8]) -> std::io::Result<()> {
    let mut out = Vec::with_capacity(5 + body.len());
    out.extend_from_slice(&((body.len() + 1) as u32).to_be_bytes());
    out.push(typ);
    out.extend_from_slice(body);
    w.write_all(&out).await
}

pub async fn read_frame<R: AsyncReadExt + Unpin>(r: &mut R, max: usize) -> std::io::Result<(u8, Vec<u8>)> {
    let mut hdr = [0u8; 4];
    r.read_exact(&mut hdr).await?;
    let n = u32::from_be_bytes(hdr) as u64;
    if n < 1 || n > max as u64 + 1 {
        return Err(std::io::Error::new(std::io::ErrorKind::InvalidData, "frame size out of range"));
    }
    let mut b = vec![0u8; n as usize];
    r.read_exact(&mut b).await?;
    let typ = b.remove(0);
    Ok((typ, b))
}

/// base64url(SHA-256(SubjectPublicKeyInfo)) without padding.
pub fn fingerprint(spki: &[u8]) -> String {
    URL_SAFE_NO_PAD.encode(Sha256::digest(spki))
}

/// A parsed goudp://host:port/<fingerprint>.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Target {
    pub host: String, // without IPv6 brackets
    pub port: u16,
    pub fp: String,
}

impl Target {
    pub fn addr(&self) -> String {
        if self.host.contains(':') {
            format!("[{}]:{}", self.host, self.port)
        } else {
            format!("{}:{}", self.host, self.port)
        }
    }
    pub fn url(&self) -> String {
        format!("goudp://{}/{}", self.addr(), self.fp)
    }
}

const URL_ERR: &str = "URL must be goudp://host:port/<fingerprint>";

/// Parses a goudp URL. A trailing `#dm=<name>` (a direct-chat link) is
/// returned separately; any other fragment or a query is refused.
pub fn parse_url(s: &str) -> Result<(Target, Option<String>), String> {
    let s = s.trim();
    let (s, dm) = match s.split_once('#') {
        Some((u, frag)) => match frag.strip_prefix("dm=") {
            Some(n) if !n.is_empty() => (u, Some(n.to_ascii_lowercase())),
            _ => return Err(URL_ERR.into()),
        },
        None => (s, None),
    };
    let rest = s
        .strip_prefix("goudp://")
        .or_else(|| s.strip_prefix("GOUDP://"))
        .ok_or(URL_ERR)?;
    if rest.contains('?') || rest.contains('@') {
        return Err(URL_ERR.into());
    }
    let (hostport, fp) = rest.split_once('/').ok_or("URL needs a fingerprint")?;
    let (host, port) = if let Some(h) = hostport.strip_prefix('[') {
        let (h, p) = h.split_once("]:").ok_or("URL needs host:port")?;
        (h, p)
    } else {
        hostport.rsplit_once(':').ok_or("URL needs host:port")?
    };
    if host.is_empty() || port.is_empty() {
        return Err("URL needs host:port".into());
    }
    let port: u16 = port.parse().map_err(|_| "URL needs host:port")?;
    match URL_SAFE_NO_PAD.decode(fp) {
        Ok(raw) if raw.len() == 32 => {}
        _ => return Err("URL needs a 32-byte base64url fingerprint".into()),
    }
    Ok((Target { host: host.to_string(), port, fp: fp.to_string() }, dm))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn parses_urls() {
        let fp = URL_SAFE_NO_PAD.encode([7u8; 32]);
        let (t, dm) = parse_url(&format!("goudp://example.com:20001/{fp}#dm=Bob")).unwrap();
        assert_eq!((t.host.as_str(), t.port, dm.as_deref()), ("example.com", 20001, Some("bob")));
        let (t, _) = parse_url(&format!("goudp://[::1]:5/{fp}")).unwrap();
        assert_eq!(t.addr(), "[::1]:5");
        assert!(parse_url(&format!("goudp://h:1/{fp}?x=1")).is_err());
        assert!(parse_url("goudp://h:1/short").is_err());
        assert!(parse_url(&format!("http://h:1/{fp}")).is_err());
    }
}
