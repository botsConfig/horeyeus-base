//! Signed self-update for the desktop app, shared by the launcher, the app
//! (to show "update ready") and the release tool.
//!
//! Server layout (R2 `horeyeus-releases/driftline/desktop/`, served by the
//! site at https://horeyeus.com/driftline/desktop/):
//!   manifest.json       {"product","version","files":{"<platform>":{"path","sha256","size"}}}
//!   manifest.json.sig   base64 Ed25519 signature of SIG_CONTEXT + manifest bytes
//!   <version>/<file>    the app binary for one platform
//!
//! Trust comes only from the signature with the public key built in here:
//! HTTPS, the site and the bucket are not trusted with the code.
//!
//! Local layout (store::state_dir()):
//!   versions/<v>/driftline[.exe]   installed app versions
//!   launcher.json                  which version runs, the fallback, a staged update

use base64::engine::general_purpose::STANDARD;
use base64::Engine;
use ed25519_dalek::{Signature, Verifier, VerifyingKey};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs;
use std::io::{Read, Write};
use std::path::{Path, PathBuf};
use std::time::Duration;

pub const VERSION: &str = env!("CARGO_PKG_VERSION");
pub const DEFAULT_BASE: &str = "https://horeyeus.com/driftline/desktop/";
pub const SIG_CONTEXT: &[u8] = b"driftline-desktop-manifest-v1\n";
/// Exit code the app uses to ask the launcher for a restart into a staged update.
pub const EXIT_RESTART: i32 = 75;
const MAX_MANIFEST: u64 = 64 << 10;
const MAX_BINARY: u64 = 200 << 20;

/// Public half of ~/.horeyeus/keys/driftline-desktop-update.ed25519.
pub const UPDATE_PUBLIC_KEY: &str = include_str!("../update-key.pub");

pub fn platform() -> &'static str {
    match (std::env::consts::OS, std::env::consts::ARCH) {
        ("linux", "x86_64") => "linux-x86_64",
        ("linux", "aarch64") => "linux-aarch64",
        ("windows", "x86_64") => "windows-x86_64",
        ("windows", "aarch64") => "windows-aarch64",
        ("macos", "aarch64") => "macos-aarch64",
        ("macos", "x86_64") => "macos-x86_64",
        _ => "unsupported",
    }
}

pub fn app_file_name() -> &'static str {
    if cfg!(windows) { "driftline.exe" } else { "driftline" }
}

/// x.y.z, compared numerically.
pub fn parse_version(v: &str) -> Option<(u64, u64, u64)> {
    let mut it = v.trim().split('.').map(|p| p.parse::<u64>().ok());
    let r = (it.next()??, it.next()??, it.next()??);
    it.next().is_none().then_some(r)
}

pub fn newer(a: &str, b: &str) -> bool {
    match (parse_version(a), parse_version(b)) {
        (Some(x), Some(y)) => x > y,
        (Some(_), None) => b.is_empty(), // nothing installed yet
        _ => false,
    }
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct FileEntry {
    pub path: String,
    pub sha256: String,
    pub size: u64,
}

#[derive(Serialize, Deserialize, Clone, Debug)]
pub struct Manifest {
    pub product: String,
    pub version: String,
    pub files: std::collections::BTreeMap<String, FileEntry>,
}

pub fn verify_manifest(bytes: &[u8], sig_b64: &str, public_b64: &str) -> Result<Manifest, String> {
    let pk: [u8; 32] = STANDARD
        .decode(public_b64.trim())
        .ok()
        .and_then(|b| b.try_into().ok())
        .ok_or("bad built-in update key")?;
    let key = VerifyingKey::from_bytes(&pk).map_err(|_| "bad built-in update key")?;
    let sig: [u8; 64] = STANDARD
        .decode(sig_b64.trim())
        .ok()
        .and_then(|b| b.try_into().ok())
        .ok_or("bad manifest signature")?;
    let mut msg = SIG_CONTEXT.to_vec();
    msg.extend_from_slice(bytes);
    key.verify(&msg, &Signature::from_bytes(&sig)).map_err(|_| "manifest signature does not verify")?;
    let m: Manifest = serde_json::from_slice(bytes).map_err(|e| format!("bad manifest: {e}"))?;
    if m.product != "driftline-desktop" || parse_version(&m.version).is_none() {
        return Err("manifest is not for Driftline desktop".into());
    }
    Ok(m)
}

#[derive(Serialize, Deserialize, Default, Clone, Debug)]
pub struct State {
    /// Version the launcher starts.
    #[serde(default)]
    pub current: String,
    /// Last version that started fine; used if `current` fails its first start.
    #[serde(default)]
    pub previous: String,
    /// Set while `current` has not yet proven it starts.
    #[serde(default)]
    pub trial: bool,
    /// Downloaded and verified, waiting for the next start.
    #[serde(default)]
    pub staged: String,
    /// Versions that failed to start: never offered again.
    #[serde(default)]
    pub bad: Vec<String>,
}

pub fn versions_dir(dir: &Path) -> PathBuf {
    dir.join("versions")
}

pub fn app_path(dir: &Path, version: &str) -> PathBuf {
    versions_dir(dir).join(version).join(app_file_name())
}

pub fn load_state(dir: &Path) -> State {
    fs::read(dir.join("launcher.json")).ok().and_then(|b| serde_json::from_slice(&b).ok()).unwrap_or_default()
}

pub fn save_state(dir: &Path, s: &State) -> std::io::Result<()> {
    fs::create_dir_all(dir)?;
    let tmp = dir.join(format!("launcher.json.tmp{}", std::process::id()));
    fs::write(&tmp, serde_json::to_vec_pretty(s).unwrap_or_default())?;
    fs::rename(&tmp, dir.join("launcher.json"))
}

pub fn base_url() -> String {
    let u = std::env::var("DRIFTLINE_UPDATE_URL").unwrap_or_else(|_| DEFAULT_BASE.into());
    let ok = u.starts_with("https://") || u.starts_with("http://127.0.0.1") || u.starts_with("http://localhost");
    let u = if ok { u } else { DEFAULT_BASE.into() };
    if u.ends_with('/') { u } else { u + "/" }
}

fn agent() -> ureq::Agent {
    ureq::AgentBuilder::new().timeout_connect(Duration::from_secs(5)).timeout_read(Duration::from_secs(30)).build()
}

fn get_limited(url: &str, max: u64) -> Result<Vec<u8>, String> {
    let r = agent().get(url).call().map_err(|e| format!("{url}: {e}"))?;
    let mut b = Vec::new();
    r.into_reader().take(max + 1).read_to_end(&mut b).map_err(|e| e.to_string())?;
    if b.len() as u64 > max {
        return Err(format!("{url}: too large"));
    }
    Ok(b)
}

/// Fetches and verifies the manifest. Returns it only if it offers a newer
/// version for this platform that is not known to be bad.
pub fn check(state: &State, base: &str, public_key: &str) -> Result<Option<(Manifest, FileEntry)>, String> {
    let bytes = get_limited(&format!("{base}manifest.json"), MAX_MANIFEST)?;
    let sig = get_limited(&format!("{base}manifest.json.sig"), 1024)?;
    let m = verify_manifest(&bytes, &String::from_utf8_lossy(&sig), public_key)?;
    let have = if state.staged.is_empty() || newer(&state.current, &state.staged) { &state.current } else { &state.staged };
    if !newer(&m.version, have) || state.bad.contains(&m.version) {
        return Ok(None);
    }
    let Some(f) = m.files.get(platform()).cloned() else { return Ok(None) };
    if f.path.contains("..") || f.path.starts_with('/') || f.size > MAX_BINARY {
        return Err("manifest entry refused".into());
    }
    Ok(Some((m, f)))
}

/// Downloads one binary into versions/<v>/, checking size and SHA-256 from the
/// signed manifest, then marks it staged. Safe to call from several processes.
pub fn download(dir: &Path, base: &str, m: &Manifest, f: &FileEntry) -> Result<(), String> {
    let vdir = versions_dir(dir).join(&m.version);
    fs::create_dir_all(&vdir).map_err(|e| e.to_string())?;
    let target = vdir.join(app_file_name());
    if !target.exists() {
        let part = vdir.join(format!(".part{}", std::process::id()));
        let r = agent().get(&format!("{base}{}", f.path)).call().map_err(|e| e.to_string())?;
        let mut reader = r.into_reader().take(f.size + 1);
        let mut out = fs::File::create(&part).map_err(|e| e.to_string())?;
        let mut h = Sha256::new();
        let mut n = 0u64;
        let mut buf = vec![0u8; 64 << 10];
        let res = (|| -> Result<(), String> {
            loop {
                let k = reader.read(&mut buf).map_err(|e| e.to_string())?;
                if k == 0 {
                    break;
                }
                n += k as u64;
                h.update(&buf[..k]);
                out.write_all(&buf[..k]).map_err(|e| e.to_string())?;
            }
            out.sync_all().map_err(|e| e.to_string())?;
            if n != f.size {
                return Err(format!("download size {n} != {}", f.size));
            }
            let got: String = h.clone().finalize().iter().map(|b| format!("{b:02x}")).collect();
            if !got.eq_ignore_ascii_case(&f.sha256) {
                return Err("download checksum does not match the signed manifest".into());
            }
            Ok(())
        })();
        drop(out);
        if let Err(e) = res {
            let _ = fs::remove_file(&part);
            return Err(e);
        }
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            fs::set_permissions(&part, fs::Permissions::from_mode(0o755)).map_err(|e| e.to_string())?;
        }
        fs::rename(&part, &target).map_err(|e| e.to_string())?;
    }
    let mut s = load_state(dir);
    if newer(&m.version, &s.current) && (s.staged.is_empty() || newer(&m.version, &s.staged)) {
        s.staged = m.version.clone();
        save_state(dir, &s).map_err(|e| e.to_string())?;
    }
    Ok(())
}

/// Moves a staged update into place before a start. Returns true if it did.
pub fn promote(dir: &Path, s: &mut State) -> bool {
    if s.staged.is_empty() || !newer(&s.staged, &s.current) || !app_path(dir, &s.staged).exists() {
        if !s.staged.is_empty() {
            s.staged.clear();
        }
        return false;
    }
    if !s.trial && !s.current.is_empty() {
        s.previous = s.current.clone();
    }
    s.current = std::mem::take(&mut s.staged);
    s.trial = true;
    true
}

/// Called after a trial version failed: go back to the previous one.
pub fn rollback(s: &mut State) -> bool {
    if !s.trial || s.previous.is_empty() || s.previous == s.current {
        return false;
    }
    s.bad.push(s.current.clone());
    s.current = s.previous.clone();
    s.trial = false;
    true
}

/// Removes versions other than current, previous and staged.
pub fn prune(dir: &Path, s: &State) {
    let Ok(rd) = fs::read_dir(versions_dir(dir)) else { return };
    for e in rd.flatten() {
        let n = e.file_name().to_string_lossy().into_owned();
        if parse_version(&n).is_some() && n != s.current && n != s.previous && n != s.staged {
            let _ = fs::remove_dir_all(e.path());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use ed25519_dalek::{Signer, SigningKey};

    #[test]
    fn versions_and_signatures() {
        assert!(newer("0.10.0", "0.9.9"));
        assert!(!newer("0.1.0", "0.1.0"));
        assert!(parse_version("1.2").is_none());
        let sk = SigningKey::from_bytes(&[9; 32]);
        let pk = STANDARD.encode(sk.verifying_key().to_bytes());
        let body = br#"{"product":"driftline-desktop","version":"0.2.0","files":{}}"#;
        let mut msg = SIG_CONTEXT.to_vec();
        msg.extend_from_slice(body);
        let sig = STANDARD.encode(sk.sign(&msg).to_bytes());
        assert_eq!(verify_manifest(body, &sig, &pk).unwrap().version, "0.2.0");
        let mut tampered = body.to_vec();
        tampered[50] ^= 1;
        assert!(verify_manifest(&tampered, &sig, &pk).is_err());
        let other = STANDARD.encode(SigningKey::from_bytes(&[8; 32]).verifying_key().to_bytes());
        assert!(verify_manifest(body, &sig, &other).is_err());
    }

    #[test]
    fn promote_and_rollback() {
        let mut s = State { current: "0.1.0".into(), staged: "0.2.0".into(), ..Default::default() };
        let dir = std::env::temp_dir().join(format!("dl-upd-{}", std::process::id()));
        fs::create_dir_all(app_path(&dir, "0.2.0").parent().unwrap()).unwrap();
        fs::write(app_path(&dir, "0.2.0"), b"x").unwrap();
        assert!(promote(&dir, &mut s));
        assert_eq!((s.current.as_str(), s.previous.as_str(), s.trial), ("0.2.0", "0.1.0", true));
        assert!(rollback(&mut s));
        assert_eq!((s.current.as_str(), s.bad[0].as_str()), ("0.1.0", "0.2.0"));
        fs::remove_dir_all(dir).unwrap();
    }
}
