//! Files kept between runs, in the same formats as cmd/horeyeus-udp:
//! identity-<fp> (base64 seed), <fp>.data (contact pins), relay.json, plus
//! recent.json (servers this app connected to).

use crate::chat::MAX_DATA;
use base64::engine::general_purpose::STANDARD;
use base64::Engine;
use rand::RngCore;
use serde::{Deserialize, Serialize};
use std::fs;
use std::io::Write;
use std::path::{Path, PathBuf};

pub fn state_dir() -> PathBuf {
    if let Some(d) = std::env::var_os("DRIFTLINE_STATE_DIR") {
        return d.into();
    }
    dirs::data_dir().unwrap_or_else(|| PathBuf::from(".")).join("driftline")
}

fn private_dir(dir: &Path) -> std::io::Result<()> {
    fs::create_dir_all(dir)?;
    #[cfg(unix)]
    {
        use std::os::unix::fs::PermissionsExt;
        fs::set_permissions(dir, fs::Permissions::from_mode(0o700))?;
    }
    Ok(())
}

fn create_exclusive(path: &Path, content: &[u8]) -> std::io::Result<()> {
    let mut o = fs::OpenOptions::new();
    o.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        o.mode(0o600);
    }
    let mut f = o.open(path)?;
    if let Err(e) = f.write_all(content).and_then(|_| f.sync_all()) {
        let _ = fs::remove_file(path);
        return Err(e);
    }
    Ok(())
}

/// The 32-byte identity seed for one server, created once. An identity made
/// by another process at the same moment is never overwritten.
pub fn identity(dir: &Path, fp: &str) -> Result<Vec<u8>, String> {
    private_dir(dir).map_err(|e| e.to_string())?;
    let path = dir.join(format!("identity-{fp}"));
    if !path.exists() {
        let mut seed = [0u8; 32];
        rand::thread_rng().fill_bytes(&mut seed);
        match create_exclusive(&path, (STANDARD.encode(seed) + "\n").as_bytes()) {
            Ok(()) => {}
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => {}
            Err(e) => return Err(e.to_string()),
        }
    }
    let text = fs::read_to_string(&path).map_err(|e| e.to_string())?;
    match STANDARD.decode(text.trim()) {
        Ok(s) if s.len() == 32 => Ok(s),
        _ => Err(format!("{} is damaged", path.display())),
    }
}

/// Atomic replace through a temporary file.
fn write_atomic(path: &Path, b: &[u8]) -> std::io::Result<()> {
    let tmp = path.with_extension(format!("tmp{}", std::process::id()));
    let _ = fs::remove_file(&tmp);
    create_exclusive(&tmp, b)?;
    fs::rename(&tmp, path).inspect_err(|_| {
        let _ = fs::remove_file(&tmp);
    })
}

pub fn load_data(dir: &Path, fp: &str) -> Result<Vec<u8>, String> {
    match fs::read(dir.join(format!("{fp}.data"))) {
        Ok(b) if b.len() > MAX_DATA => Err("saved contact keys are too large".into()),
        Ok(b) => Ok(b),
        Err(e) if e.kind() == std::io::ErrorKind::NotFound => Ok(vec![]),
        Err(e) => Err(e.to_string()),
    }
}

pub fn save_data(dir: &Path, fp: &str, b: &[u8]) -> Result<(), String> {
    write_atomic(&dir.join(format!("{fp}.data")), b).map_err(|e| e.to_string())
}

#[derive(Serialize, Deserialize, Default, Clone)]
pub struct Recent {
    pub url: String,
    #[serde(default)]
    pub name: String, // our username there
    #[serde(default)]
    pub last: i64,
}

pub fn recent(dir: &Path) -> Vec<Recent> {
    fs::read(dir.join("recent.json")).ok().and_then(|b| serde_json::from_slice(&b).ok()).unwrap_or_default()
}

pub fn remember(dir: &Path, url: &str, name: &str) {
    let mut list = recent(dir);
    let prev = list.iter().position(|r| r.url == url).map(|i| list.remove(i));
    let name = if name.is_empty() { prev.map(|p| p.name).unwrap_or_default() } else { name.to_string() };
    let now = chrono::Utc::now().timestamp();
    list.insert(0, Recent { url: url.into(), name, last: now });
    list.truncate(12);
    if private_dir(dir).is_ok() {
        let _ = write_atomic(&dir.join("recent.json"), &serde_json::to_vec_pretty(&list).unwrap_or_default());
    }
}

pub fn forget(dir: &Path, url: &str) {
    let mut list = recent(dir);
    list.retain(|r| r.url != url);
    let _ = write_atomic(&dir.join("recent.json"), &serde_json::to_vec_pretty(&list).unwrap_or_default());
}

#[derive(Serialize, Deserialize, Default)]
struct RelayCache {
    addr: String,
    fetched: i64,
}

const RELAY_INFO_URL: &str = "https://horeyeus.com/api/driftline?action=relay";
const RELAY_FRESH: i64 = 6 * 3600;

fn valid_relay(a: &str) -> Option<String> {
    let (h, p) = a.rsplit_once(':')?;
    (!h.is_empty() && p.parse::<u16>().is_ok()).then(|| a.to_string())
}

/// The relay every connection goes through so chat servers never see the
/// user's IP (relayinfo.Addr). HOREYEUS_UDP_RELAY overrides ("off" = direct);
/// otherwise the address horeyeus.com publishes, cached for 6 hours. While
/// none is published or reachable, connections are direct. Blocking.
pub fn relay_addr(dir: &Path) -> Option<String> {
    match std::env::var("HOREYEUS_UDP_RELAY").as_deref() {
        Ok("off") => return None,
        Ok(v) if !v.is_empty() => return Some(v.to_string()),
        _ => {}
    }
    let path = dir.join("relay.json");
    let cached: RelayCache = fs::read(&path).ok().and_then(|b| serde_json::from_slice(&b).ok()).unwrap_or_default();
    let now = chrono::Utc::now().timestamp();
    if cached.fetched > now - RELAY_FRESH {
        return valid_relay(&cached.addr);
    }
    let url = std::env::var("HOREYEUS_UDP_RELAY_INFO").unwrap_or_else(|_| RELAY_INFO_URL.into());
    let agent = ureq::AgentBuilder::new().timeout(std::time::Duration::from_secs(5)).build();
    #[derive(Deserialize)]
    struct Info {
        relay: Option<String>,
    }
    let Ok(info) = agent.get(&url).call().and_then(|r| r.into_json::<Info>().map_err(Into::into)) else {
        return valid_relay(&cached.addr); // offline: keep the last known relay
    };
    let addr = info.relay.as_deref().and_then(valid_relay).unwrap_or_default();
    if private_dir(dir).is_ok() {
        let _ = write_atomic(&path, &serde_json::to_vec(&RelayCache { addr: addr.clone(), fetched: now }).unwrap_or_default());
    }
    valid_relay(&addr)
}
