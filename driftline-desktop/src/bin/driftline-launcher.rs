//! Driftline launcher: starts the installed app, applies a staged update
//! first, falls back to the previous version if a new one does not start,
//! and fetches the next update (signed) in the background while the app runs.
//!
//!   driftline-launcher [goudp://...]      start (shortcuts and goudp:// links point here)
//!   driftline-launcher --install          install from this folder (needs ./driftline next to it)
//!   driftline-launcher --uninstall        remove shortcuts and installed versions (keeps chats/keys)
//!   driftline-launcher --check-update     check, download and stage now; print what happened

#![cfg_attr(windows, windows_subsystem = "windows")]

use driftline::store;
use driftline::update::{self, State, EXIT_RESTART};
use std::fs;
use std::path::{Path, PathBuf};
use std::process::{Child, Command};
use std::time::{Duration, Instant};

const TRIAL_WINDOW: Duration = Duration::from_secs(30);

fn log(dir: &Path, msg: &str) {
    use std::io::Write;
    let _ = fs::create_dir_all(dir);
    let line = format!("{} {msg}\n", chrono::Local::now().format("%Y-%m-%d %H:%M:%S"));
    eprint!("{line}");
    let path = dir.join("launcher.log");
    if fs::metadata(&path).map(|m| m.len() > 256 << 10).unwrap_or(false) {
        let _ = fs::rename(&path, dir.join("launcher.log.1"));
    }
    if let Ok(mut f) = fs::OpenOptions::new().create(true).append(true).open(path) {
        let _ = f.write_all(line.as_bytes());
    }
}

fn main() {
    let dir = store::state_dir();
    let args: Vec<String> = std::env::args().skip(1).collect();
    let interactive = matches!(args.first().map(String::as_str), Some("--install" | "--uninstall" | "--check-update" | "--version"));
    let code = match args.first().map(String::as_str) {
        Some("--install") => install(&dir).map(|_| 0),
        Some("--uninstall") => uninstall(&dir).map(|_| 0),
        Some("--check-update") => check_now(&dir).map(|_| 0),
        Some("--version") => {
            println!("driftline-launcher {}", update::VERSION);
            Ok(0)
        }
        _ => run(&dir, &args),
    };
    match code {
        Ok(c) => std::process::exit(c),
        Err(e) => {
            log(&dir, &format!("error: {e}"));
            if !interactive {
                alert(&e); // started from a shortcut or link: no terminal shows stderr
            }
            std::process::exit(1)
        }
    }
}

/// Shows an error when there is no terminal to read it.
fn alert(msg: &str) {
    let text = format!("Driftline could not start: {msg}");
    #[cfg(target_os = "linux")]
    let _ = Command::new("notify-send").args(["Driftline", &text]).status();
    #[cfg(target_os = "macos")]
    let _ = Command::new("osascript").args(["-e", &format!("display alert \"Driftline\" message {:?}", text)]).status();
    #[cfg(windows)]
    let _ = Command::new("powershell")
        .args(["-NoProfile", "-Command", &format!("Add-Type -AssemblyName PresentationFramework; [System.Windows.MessageBox]::Show('{}')", text.replace('\'', "''"))])
        .status();
}

fn check_now(dir: &Path) -> Result<(), String> {
    let base = update::base_url();
    let s = update::load_state(dir);
    println!("installed: {:?}, staged: {:?}, platform {}", s.current, s.staged, update::platform());
    match update::check(&s, &base, update::UPDATE_PUBLIC_KEY)? {
        None => println!("no newer version at {base}"),
        Some((m, f)) => {
            update::download(dir, &base, &m, &f)?;
            println!("staged {} (applied at the next start)", m.version);
        }
    }
    Ok(())
}

fn background_update(dir: PathBuf) {
    if std::env::var_os("DRIFTLINE_NO_UPDATE").is_some() {
        return;
    }
    std::thread::spawn(move || {
        std::thread::sleep(Duration::from_secs(3)); // let the app start first
        let base = update::base_url();
        let s = update::load_state(&dir);
        match update::check(&s, &base, update::UPDATE_PUBLIC_KEY) {
            Ok(None) => {}
            Ok(Some((m, f))) => match update::download(&dir, &base, &m, &f) {
                Ok(()) => log(&dir, &format!("update {} staged", m.version)),
                Err(e) => log(&dir, &format!("update {} failed: {e}", m.version)),
            },
            Err(e) => log(&dir, &format!("update check: {e}")),
        }
    });
}

fn spawn(dir: &Path, version: &str, args: &[String], health: &Path) -> Result<Child, String> {
    let _ = fs::remove_file(health);
    Command::new(update::app_path(dir, version))
        .args(args)
        .env("DRIFTLINE_LAUNCHER", "1")
        .env("DRIFTLINE_HEALTH_FILE", health)
        .spawn()
        .map_err(|e| format!("starting {version}: {e}"))
}

fn run(dir: &Path, args: &[String]) -> Result<i32, String> {
    let mut s = update::load_state(dir);
    if s.current.is_empty() || !update::app_path(dir, &s.current).exists() {
        // First start from an unpacked download: install what lies next to us.
        install_app_from_bundle(dir, &mut s)?;
    }
    if update::promote(dir, &mut s) {
        log(dir, &format!("starting new version {} (fallback {})", s.current, s.previous));
    }
    update::save_state(dir, &s).map_err(|e| e.to_string())?;
    update::prune(dir, &s);
    background_update(dir.to_path_buf());

    let health = dir.join(format!("health-{}", std::process::id()));
    loop {
        let mut child = spawn(dir, &s.current, args, &health)?;
        if s.trial {
            let started = Instant::now();
            let ok = loop {
                if health.exists() {
                    break true;
                }
                if let Ok(Some(_)) = child.try_wait() {
                    break health.exists();
                }
                if started.elapsed() > TRIAL_WINDOW {
                    break false;
                }
                std::thread::sleep(Duration::from_millis(200));
            };
            if ok {
                s.trial = false;
                update::save_state(dir, &s).map_err(|e| e.to_string())?;
                log(dir, &format!("version {} started fine", s.current));
            } else {
                let _ = child.kill();
                let _ = child.wait();
                let failed = s.current.clone();
                if update::rollback(&mut s) {
                    update::save_state(dir, &s).map_err(|e| e.to_string())?;
                    log(dir, &format!("version {failed} did not start; back to {}", s.current));
                    continue;
                }
                return Err(format!("version {failed} did not start and there is no earlier version"));
            }
        }
        let status = child.wait().map_err(|e| e.to_string())?;
        let _ = fs::remove_file(&health);
        if status.code() == Some(EXIT_RESTART) {
            s = update::load_state(dir);
            if update::promote(dir, &mut s) {
                log(dir, &format!("restarting into {}", s.current));
            }
            update::save_state(dir, &s).map_err(|e| e.to_string())?;
            continue;
        }
        return Ok(status.code().unwrap_or(0));
    }
}

fn exe_dir() -> Result<PathBuf, String> {
    std::env::current_exe()
        .map_err(|e| e.to_string())?
        .parent()
        .map(Path::to_path_buf)
        .ok_or_else(|| "no executable folder".into())
}

/// Copies ./driftline (next to this launcher) into versions/<its version>/.
fn install_app_from_bundle(dir: &Path, s: &mut State) -> Result<(), String> {
    let src = exe_dir()?.join(update::app_file_name());
    if !src.exists() {
        // Run from the installed launcher (no bundle next to it): keep the
        // installed version and just refresh the launcher and shortcuts.
        if !s.current.is_empty() && update::app_path(dir, &s.current).exists() {
            return Ok(());
        }
        // The launcher was downloaded on its own: fetch the newest signed app.
        return install_app_from_server(dir, s).map_err(|e| format!("Driftline is not installed and the download failed: {e}"));
    }
    let out = Command::new(&src).arg("--version").output().map_err(|e| format!("{}: {e}", src.display()))?;
    let text = String::from_utf8_lossy(&out.stdout);
    let version = text.split_whitespace().last().filter(|v| update::parse_version(v).is_some()).ok_or("cannot read the app version")?;
    let dest = update::app_path(dir, version);
    fs::create_dir_all(dest.parent().unwrap()).map_err(|e| e.to_string())?;
    let tmp = dest.with_extension("new");
    fs::copy(&src, &tmp).map_err(|e| e.to_string())?;
    fs::rename(&tmp, &dest).map_err(|e| e.to_string())?;
    if update::newer(version, &s.current) || s.current.is_empty() || !update::app_path(dir, &s.current).exists() {
        if !s.current.is_empty() && update::app_path(dir, &s.current).exists() {
            s.previous = s.current.clone();
        }
        s.current = version.to_string();
        s.trial = false;
    }
    s.bad.retain(|b| b != version);
    Ok(())
}

/// Downloads the newest app from the update server (signed manifest, checked hash) and makes it current.
fn install_app_from_server(dir: &Path, s: &mut State) -> Result<(), String> {
    let base = update::base_url();
    println!("Downloading Driftline from {base} ...");
    let (m, f) = update::check(s, &base, update::UPDATE_PUBLIC_KEY)?.ok_or_else(|| format!("no release for {}", update::platform()))?;
    update::download(dir, &base, &m, &f)?;
    *s = update::load_state(dir); // download() recorded the staged version on disk
    if !update::promote(dir, s) {
        return Err("the downloaded version could not be installed".into());
    }
    s.trial = false; // nothing to fall back to
    Ok(())
}

const ICON_SVG: &str = include_str!("../../assets/driftline.svg");

fn install(dir: &Path) -> Result<(), String> {
    let mut s = update::load_state(dir);
    install_app_from_bundle(dir, &mut s)?;
    update::save_state(dir, &s).map_err(|e| e.to_string())?;
    let bin = dir.join("bin");
    fs::create_dir_all(&bin).map_err(|e| e.to_string())?;
    let launcher = bin.join(if cfg!(windows) { "driftline-launcher.exe" } else { "driftline-launcher" });
    let me = std::env::current_exe().map_err(|e| e.to_string())?;
    if me != launcher {
        let tmp = launcher.with_extension("new");
        fs::copy(&me, &tmp).map_err(|e| e.to_string())?;
        fs::rename(&tmp, &launcher).map_err(|e| e.to_string())?;
    }
    shortcuts(&launcher)?;
    println!("Driftline {} installed. Start it from your applications menu or run {}", s.current, launcher.display());
    Ok(())
}

#[cfg(target_os = "linux")]
fn shortcuts(launcher: &Path) -> Result<(), String> {
    let data = dirs::data_dir().ok_or("no data folder")?;
    let icon = data.join("icons/hicolor/scalable/apps/com.horeyeus.Driftline.svg");
    fs::create_dir_all(icon.parent().unwrap()).map_err(|e| e.to_string())?;
    fs::write(&icon, ICON_SVG).map_err(|e| e.to_string())?;
    let apps = data.join("applications");
    fs::create_dir_all(&apps).map_err(|e| e.to_string())?;
    let entry = format!(
        "[Desktop Entry]\nType=Application\nName=Driftline\nGenericName=Encrypted chat\n\
         Comment=End-to-end encrypted chat, voice and video over goudp://\n\
         Exec=\"{}\" %u\nIcon=com.horeyeus.Driftline\nTerminal=false\n\
         Categories=Network;Chat;InstantMessaging;\nMimeType=x-scheme-handler/goudp;\n\
         StartupWMClass=com.horeyeus.driftline\n",
        launcher.display()
    );
    fs::write(apps.join("com.horeyeus.Driftline.desktop"), entry).map_err(|e| e.to_string())?;
    let _ = Command::new("update-desktop-database").arg(&apps).status();
    // goudp:// links stay with whatever opens them today (the HOR EYE US browser) unless none does.
    let current = Command::new("xdg-mime").args(["query", "default", "x-scheme-handler/goudp"]).output();
    if current.map(|o| o.stdout.iter().all(|c| c.is_ascii_whitespace())).unwrap_or(false) {
        let _ = Command::new("xdg-mime").args(["default", "com.horeyeus.Driftline.desktop", "x-scheme-handler/goudp"]).status();
    }
    Ok(())
}

#[cfg(windows)]
fn shortcuts(launcher: &Path) -> Result<(), String> {
    let programs = dirs::data_dir().ok_or("no data folder")?.join("Microsoft\\Windows\\Start Menu\\Programs\\Driftline.lnk");
    let ps = format!(
        "$s=(New-Object -ComObject WScript.Shell).CreateShortcut('{}');$s.TargetPath='{}';$s.Description='Driftline encrypted chat';$s.Save()",
        programs.display().to_string().replace('\'', "''"),
        launcher.display().to_string().replace('\'', "''")
    );
    Command::new("powershell").args(["-NoProfile", "-Command", &ps]).status().map_err(|e| e.to_string())?;
    // goudp:// links, per user, only if nothing claims them yet.
    let key = r"HKCU\Software\Classes\goudp";
    let exists = Command::new("reg").args(["query", key]).output().map(|o| o.status.success()).unwrap_or(false);
    if !exists {
        let cmd = format!("\"{}\" \"%1\"", launcher.display());
        for args in [
            vec!["add", key, "/ve", "/d", "URL:goudp", "/f"],
            vec!["add", key, "/v", "URL Protocol", "/d", "", "/f"],
            vec!["add", &format!(r"{key}\shell\open\command"), "/ve", "/d", &cmd, "/f"],
        ] {
            let _ = Command::new("reg").args(&args).status();
        }
    }
    Ok(())
}

#[cfg(target_os = "macos")]
fn shortcuts(launcher: &Path) -> Result<(), String> {
    let app = dirs::home_dir().ok_or("no home folder")?.join("Applications/Driftline.app/Contents");
    fs::create_dir_all(app.join("MacOS")).map_err(|e| e.to_string())?;
    let script = format!("#!/bin/sh\nexec \"{}\" \"$@\"\n", launcher.display());
    let exe = app.join("MacOS/Driftline");
    fs::write(&exe, script).map_err(|e| e.to_string())?;
    use std::os::unix::fs::PermissionsExt;
    fs::set_permissions(&exe, fs::Permissions::from_mode(0o755)).map_err(|e| e.to_string())?;
    let plist = format!(
        r#"<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleName</key><string>Driftline</string>
<key>CFBundleIdentifier</key><string>com.horeyeus.driftline</string>
<key>CFBundleExecutable</key><string>Driftline</string>
<key>CFBundleShortVersionString</key><string>{}</string>
<key>NSMicrophoneUsageDescription</key><string>Driftline uses the microphone for calls.</string>
<key>NSCameraUsageDescription</key><string>Driftline uses the camera for video calls.</string>
</dict></plist>
"#,
        update::VERSION
    );
    fs::write(app.join("Info.plist"), plist).map_err(|e| e.to_string())
}

#[cfg(not(any(target_os = "linux", windows, target_os = "macos")))]
fn shortcuts(_: &Path) -> Result<(), String> {
    Ok(())
}

fn uninstall(dir: &Path) -> Result<(), String> {
    #[cfg(target_os = "linux")]
    if let Some(data) = dirs::data_dir() {
        let _ = fs::remove_file(data.join("applications/com.horeyeus.Driftline.desktop"));
        let _ = fs::remove_file(data.join("icons/hicolor/scalable/apps/com.horeyeus.Driftline.svg"));
    }
    #[cfg(windows)]
    if let Some(data) = dirs::data_dir() {
        let _ = fs::remove_file(data.join("Microsoft\\Windows\\Start Menu\\Programs\\Driftline.lnk"));
    }
    #[cfg(target_os = "macos")]
    if let Some(h) = dirs::home_dir() {
        let _ = fs::remove_dir_all(h.join("Applications/Driftline.app"));
    }
    let _ = fs::remove_dir_all(update::versions_dir(dir));
    let _ = fs::remove_file(dir.join("launcher.json"));
    println!("Removed. Your keys and contacts stay in {} (delete that folder to remove them too).", dir.display());
    Ok(())
}
