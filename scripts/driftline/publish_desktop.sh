#!/usr/bin/env bash
# Publishes a signed Driftline desktop release to the auto-updater.
# Usage: publish_desktop.sh <version> <platform>=<binary> [<platform>=<binary>...]
#   platforms: linux-x86_64 linux-aarch64 windows-x86_64 macos-aarch64 macos-x86_64
# Signs with ~/.horeyeus/keys/driftline-desktop-update.ed25519 (override: DRIFTLINE_UPDATE_KEY) and
# uploads to R2 horeyeus-releases/driftline/desktop/, served at https://horeyeus.com/driftline/desktop/.
# Order: binaries, signature, manifest — until the manifest lands nobody is offered a half upload.
set -euo pipefail
VERSION="$1"; shift
HERE="$(cd "$(dirname "$0")/../.." && pwd)"
KEY="${DRIFTLINE_UPDATE_KEY:-$HOME/.horeyeus/keys/driftline-desktop-update.ed25519}"
SITE="${SITE:-https://horeyeus.com}"
OUT="$(mktemp -d)"; trap 'rm -rf "$OUT"' EXIT
mkdir -p "$OUT/node_modules"  # wrangler wants this in its working folder (EACCES otherwise)
(cd "$HERE/driftline-desktop" && cargo build --release --bin driftline-release >/dev/null)
"$HERE/driftline-desktop/target/release/driftline-release" sign "$KEY" "$VERSION" "$OUT" "$@"
live="$(curl -fsS -m 20 "$SITE/driftline/desktop/manifest.json" 2>/dev/null | python3 -I -c 'import json,sys; print(json.load(sys.stdin)["version"])' || echo 0.0.0)"
if [ "${FORCE:-0}" != 1 ] && [ "$(printf '%s\n%s\n' "$live" "$VERSION" | sort -V | tail -1)" = "$live" ]; then
  echo "v$VERSION is not newer than the live v$live (FORCE=1 overrides)" >&2; exit 1
fi
r2() { (cd "$OUT" && npx --yes wrangler@4 r2 object "$@" --remote); }
for f in "$OUT/$VERSION"/*; do r2 put "horeyeus-releases/driftline/desktop/$VERSION/$(basename "$f")" --file "$f"; done
r2 put horeyeus-releases/driftline/desktop/manifest.json.sig --file "$OUT/manifest.json.sig" --content-type text/plain
r2 put horeyeus-releases/driftline/desktop/manifest.json --file "$OUT/manifest.json" --content-type application/json
# Stand-alone launchers for the website download (they fetch the app on --install): LAUNCHER_<platform>=<file>.
for p in linux-x86_64 linux-aarch64 windows-x86_64 macos-aarch64 macos-x86_64; do
  v="LAUNCHER_${p//-/_}"; f="${!v:-}"; [ -n "$f" ] || continue
  ext=""; [ "${p%%-*}" = windows ] && ext=".exe"
  r2 put "horeyeus-releases/driftline/desktop/driftline-launcher-$p$ext" --file "$f" --content-type application/octet-stream
done
echo "published $VERSION; check: curl $SITE/driftline/desktop/manifest.json"
