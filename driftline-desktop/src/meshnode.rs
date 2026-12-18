//! Runs the embedded mesh node (driftline-node) as a child process. It serves the chat protocol
//! on a local goudp:// address, so the rest of the app treats the mesh like any server.

use std::io::{BufRead, BufReader, Write};
use std::path::{Path, PathBuf};
use std::process::{Child, ChildStdin, Command, Stdio};
use std::sync::{Arc, Mutex};
use std::time::Duration;

#[cfg(not(no_mesh))]
const NODE: &[u8] = include_bytes!(concat!(env!("OUT_DIR"), "/driftline-node"));
#[cfg(no_mesh)]
const NODE: &[u8] = b"";

pub fn available() -> bool {
    !NODE.is_empty()
}

/// What the node reports while it runs.
#[derive(Default, Clone)]
pub struct Status {
    pub mode: String, // "direct", "relayed", "offline"
    pub peers: u32,
}

pub struct MeshNode {
    child: Child,
    _stdin: ChildStdin, // closing it stops the node
    pub url: String,
    pub id: String,
    pub link: String,
    pub name: String,
    pub status: Arc<Mutex<Status>>,
}

impl Drop for MeshNode {
    fn drop(&mut self) {
        // Closing stdin (dropping _stdin) ends the node; give it a moment, then make sure.
        std::thread::sleep(Duration::from_millis(200));
        let _ = self.child.kill();
        let _ = self.child.wait();
    }
}

fn install(dir: &Path) -> Result<PathBuf, String> {
    use sha2::{Digest, Sha256};
    let tag: String = Sha256::digest(NODE).iter().take(6).map(|b| format!("{b:02x}")).collect();
    let bin = dir.join("bin");
    std::fs::create_dir_all(&bin).map_err(|e| e.to_string())?;
    let path = bin.join(format!("driftline-node-{tag}{}", if cfg!(windows) { ".exe" } else { "" }));
    if !path.exists() {
        let tmp = path.with_extension("tmp");
        std::fs::write(&tmp, NODE).map_err(|e| e.to_string())?;
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            std::fs::set_permissions(&tmp, std::fs::Permissions::from_mode(0o755)).map_err(|e| e.to_string())?;
        }
        std::fs::rename(&tmp, &path).map_err(|e| e.to_string())?;
    }
    Ok(path)
}

/// Starts the node with the app's state directory and waits for its local address.
pub fn start(dir: &Path, name: &str, on_change: impl Fn() + Send + 'static) -> Result<MeshNode, String> {
    if !available() {
        return Err("this build has no mesh node".into());
    }
    let bin = install(dir)?;
    let mut cmd = Command::new(bin);
    cmd.arg("-state").arg(dir.join("mesh")).arg("-client-state").arg(dir).arg("-name").arg(name);
    if let Ok(b) = std::env::var("DRIFTLINE_BOOTSTRAP") {
        cmd.arg("-bootstrap").arg(b);
    }
    if let Ok(l) = std::env::var("DRIFTLINE_MESH_LISTEN") {
        cmd.arg("-listen").arg(l);
    }
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        cmd.creation_flags(0x08000000); // no console window
    }
    let mut child = cmd
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::null())
        .spawn()
        .map_err(|e| format!("starting the mesh node: {e}"))?;
    let stdin = child.stdin.take().unwrap();
    let stdout = BufReader::new(child.stdout.take().unwrap());
    let status = Arc::new(Mutex::new(Status::default()));
    let (tx, rx) = std::sync::mpsc::channel::<(String, String)>();
    let st = status.clone();
    std::thread::spawn(move || {
        for line in stdout.lines().map_while(Result::ok) {
            let (k, v) = line.split_once(' ').unwrap_or((&line, ""));
            if k == "STATE" {
                let mut it = v.split_whitespace();
                let mut s = st.lock().unwrap();
                s.mode = it.next().unwrap_or("").into();
                s.peers = it.next().and_then(|p| p.parse().ok()).unwrap_or(0);
                drop(s);
                on_change();
            } else {
                let _ = tx.send((k.to_string(), v.to_string()));
            }
        }
    });
    let (mut url, mut id, mut link) = (String::new(), String::new(), String::new());
    while url.is_empty() {
        match rx.recv_timeout(Duration::from_secs(15)) {
            Ok((k, v)) => match k.as_str() {
                "URL" => url = v,
                "ID" => id = v,
                "LINK" => link = v,
                "ERR" => return Err(v),
                _ => {}
            },
            Err(_) => {
                let _ = child.kill();
                return Err("the mesh node did not start".into());
            }
        }
    }
    let mut s = stdin;
    let _ = s.flush();
    Ok(MeshNode { child, _stdin: s, url, id, link, name: name.to_string(), status })
}
