//! Release tool for the desktop updater.
//!
//!   driftline-release keygen <secret-key-file>          new Ed25519 key (0600), prints the public key
//!   driftline-release sign <secret-key-file> <version> <out-dir> <platform>=<binary>...
//!        copies each binary to <out-dir>/<version>/driftline-<version>-<platform>[.exe]
//!        and writes <out-dir>/manifest.json + manifest.json.sig
//!
//! Upload <out-dir> to R2 horeyeus-releases/driftline/desktop/ with
//! scripts/driftline/publish_desktop.sh (binaries first, signature, manifest last).

use base64::engine::general_purpose::STANDARD;
use base64::Engine;
use driftline::update::{self, FileEntry, Manifest, SIG_CONTEXT};
use ed25519_dalek::{Signer, SigningKey};
use sha2::{Digest, Sha256};
use std::fs;
use std::path::Path;

fn die(msg: impl std::fmt::Display) -> ! {
    eprintln!("driftline-release: {msg}");
    std::process::exit(1)
}

fn load_key(path: &str) -> SigningKey {
    let text = fs::read_to_string(path).unwrap_or_else(|e| die(format!("{path}: {e}")));
    let seed: [u8; 32] = STANDARD
        .decode(text.trim())
        .ok()
        .and_then(|b| b.try_into().ok())
        .unwrap_or_else(|| die("damaged key file"));
    SigningKey::from_bytes(&seed)
}

fn main() {
    let a: Vec<String> = std::env::args().collect();
    match a.get(1).map(String::as_str) {
        Some("keygen") if a.len() == 3 => {
            let path = Path::new(&a[2]);
            if path.exists() {
                die("key file exists; refusing to overwrite");
            }
            let sk = SigningKey::generate(&mut rand::rngs::OsRng);
            let mut o = fs::OpenOptions::new();
            o.write(true).create_new(true);
            #[cfg(unix)]
            {
                use std::os::unix::fs::OpenOptionsExt;
                o.mode(0o600);
            }
            use std::io::Write;
            o.open(path)
                .and_then(|mut f| f.write_all((STANDARD.encode(sk.to_bytes()) + "\n").as_bytes()))
                .unwrap_or_else(|e| die(e));
            println!("{}", STANDARD.encode(sk.verifying_key().to_bytes()));
        }
        Some("pubkey") if a.len() == 3 => println!("{}", STANDARD.encode(load_key(&a[2]).verifying_key().to_bytes())),
        Some("sign") if a.len() >= 6 => {
            let sk = load_key(&a[2]);
            let version = &a[3];
            if update::parse_version(version).is_none() {
                die("version must be x.y.z");
            }
            let out = Path::new(&a[4]);
            fs::create_dir_all(out.join(version)).unwrap_or_else(|e| die(e));
            let mut files = std::collections::BTreeMap::new();
            for spec in &a[5..] {
                let (plat, bin) = spec.split_once('=').unwrap_or_else(|| die("use <platform>=<binary>"));
                let data = fs::read(bin).unwrap_or_else(|e| die(format!("{bin}: {e}")));
                let ext = if plat.starts_with("windows") { ".exe" } else { "" };
                let rel = format!("{version}/driftline-{version}-{plat}{ext}");
                fs::write(out.join(&rel), &data).unwrap_or_else(|e| die(e));
                let sha: String = Sha256::digest(&data).iter().map(|b| format!("{b:02x}")).collect();
                files.insert(plat.to_string(), FileEntry { path: rel, sha256: sha, size: data.len() as u64 });
            }
            let m = Manifest { product: "driftline-desktop".into(), version: version.clone(), files };
            let body = serde_json::to_vec_pretty(&m).unwrap();
            let mut msg = SIG_CONTEXT.to_vec();
            msg.extend_from_slice(&body);
            let sig = STANDARD.encode(sk.sign(&msg).to_bytes());
            let pk = STANDARD.encode(sk.verifying_key().to_bytes());
            update::verify_manifest(&body, &sig, &pk).unwrap_or_else(|e| die(e));
            if pk.trim() != update::UPDATE_PUBLIC_KEY.trim() {
                eprintln!("warning: this key is not the one built into the app; installed apps will refuse this release");
            }
            fs::write(out.join("manifest.json"), &body).unwrap_or_else(|e| die(e));
            fs::write(out.join("manifest.json.sig"), sig + "\n").unwrap_or_else(|e| die(e));
            println!("signed {version}: {}", out.display());
        }
        _ => die("usage: keygen <key> | pubkey <key> | sign <key> <version> <out-dir> <platform>=<binary>..."),
    }
}
