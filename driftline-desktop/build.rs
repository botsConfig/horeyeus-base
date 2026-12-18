// Builds driftline-node (the Go mesh node, goweb/udpchat/cmd/driftline-node) for the target and
// embeds it, so the one app binary the updater ships carries the mesh too. Without Go the app
// builds without the mesh ("no_mesh").
use std::path::PathBuf;
use std::process::Command;

fn main() {
    println!("cargo::rustc-check-cfg=cfg(no_mesh)");
    let src = PathBuf::from("../goweb/udpchat");
    println!("cargo::rerun-if-changed=../goweb/udpchat/cmd/driftline-node");
    println!("cargo::rerun-if-changed=../goweb/udpchat/internal");
    let out = PathBuf::from(std::env::var("OUT_DIR").unwrap()).join("driftline-node");
    let os = match std::env::var("CARGO_CFG_TARGET_OS").unwrap().as_str() {
        "macos" => "darwin",
        o => o,
    }
    .to_string();
    let arch = match std::env::var("CARGO_CFG_TARGET_ARCH").unwrap().as_str() {
        "x86_64" => "amd64",
        "aarch64" => "arm64",
        a => a,
    }
    .to_string();
    let ok = Command::new("go")
        .current_dir(&src)
        .env("CGO_ENABLED", "0")
        .env("GOOS", &os)
        .env("GOARCH", &arch)
        .args(["build", "-buildvcs=false", "-trimpath", "-ldflags=-s -w", "-o"])
        .arg(&out)
        .arg("./cmd/driftline-node")
        .status()
        .map(|s| s.success())
        .unwrap_or(false);
    if !ok {
        println!("cargo::warning=go is missing or failed: building without the mesh");
        std::fs::write(&out, b"").unwrap();
        println!("cargo::rustc-cfg=no_mesh");
    }
}
