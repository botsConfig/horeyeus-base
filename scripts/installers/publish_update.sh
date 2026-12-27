#!/usr/bin/env bash
# Delivers a built release to the auto-updater: every installed browser picks it up at its next start.
# Usage: publish_update.sh <folder with the CI build outputs> <version>
# Needs write access to the horeyeus-releases bucket (local `wrangler login`, or CLOUDFLARE_API_TOKEN in CI).
set -euo pipefail
SRC="$(cd "$1" && pwd)"; VERSION="$2"
BUCKET=horeyeus-releases
SITE="${SITE:-https://horeyeus.com}"
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK/node_modules"  # wrangler wants this in its working folder (EACCES otherwise)
r2() { (cd "$WORK" && npx --yes wrangler@4 r2 object "$@" --remote); }
live() { curl -fsS -m 30 "$SITE/api/releases?t=$RANDOM" | python3 -I -c 'import json,sys; print(json.load(sys.stdin)["version"])'; }

# The updater only moves forward, so a version that is not newer would reach nobody.
now="$(live)"
if [ "${FORCE:-0}" != 1 ] && [ "$(printf '%s\n%s\n' "$now" "$VERSION" | sort -V | tail -1)" = "$now" ]; then
  echo "v$VERSION is not newer than the live v$now: bump the version first (FORCE=1 overrides)" >&2; exit 1
fi

# "key in the bucket:name of the build output". The keys are the names the site's release and download pages serve
# and installed updaters ask for, so they keep their earlier spelling; change them only together with the site.
FILES="Horeyeus-Base-Setup-x64.exe:PEROW-Setup-x64.exe
Horeyeus-Base-macOS-arm64.pkg:PEROW-macOS-arm64.pkg
Horeyeus-Base-macOS-x86_64.pkg:PEROW-macOS-x86_64.pkg
Horeyeus-Base-macOS-arm64.tar.gz:PEROW-macOS-arm64.tar.gz
Horeyeus-Base-macOS-x86_64.tar.gz:PEROW-macOS-x86_64.tar.gz
horeyeus-base-1.0.0-linux-x86_64.tar.gz:perow-linux-x86_64.tar.gz"
KEYS=""
for entry in $FILES; do
  key="${entry%%:*}"; name="${entry#*:}"; KEYS="$KEYS${KEYS:+$'\n'}$key"
  file="$(find "$SRC" -type f -name "$name" -print -quit)"
  [ -n "$file" ] || { echo "missing build output: $name" >&2; exit 1; }
  cp "$file" "$WORK/$key"
done

# Keep the checksum lines of everything else in the bucket (the Android app).
r2 get "$BUCKET/SHA256SUMS.txt" --file "$WORK/old.sums"
awk -v keys="$KEYS" 'BEGIN { split(keys, k, "\n"); for (i in k) mine[k[i]] = 1 }
  { f = $2; sub(/^\*/, "", f); if (!(f in mine)) print }' "$WORK/old.sums" > "$WORK/SHA256SUMS.txt"
(cd "$WORK" && sha256sum $KEYS >> SHA256SUMS.txt)
printf '%s\n' "$VERSION" > "$WORK/VERSION.txt"

# Files first, then checksums, then the version: until the last step nobody is offered a half upload.
for key in $KEYS SHA256SUMS.txt VERSION.txt; do r2 put "$BUCKET/$key" --file "$WORK/$key"; done
# Per-platform markers take precedence over VERSION.txt in the releases API.
for platform in windows macos linux; do
  r2 put "$BUCKET/VERSION-$platform.txt" --file "$WORK/VERSION.txt"
done

for _ in $(seq 1 30); do [ "$(live)" = "$VERSION" ] && break; sleep 10; done
[ "$(live)" = "$VERSION" ] || { echo "uploaded, but $SITE still reports v$(live) (is releases.js deployed?)" >&2; exit 1; }
curl -fsS -m 30 "$SITE/api/releases?t=$RANDOM" > "$WORK/manifest.json"
python3 -I - "$WORK/manifest.json" <<'PY'
import hashlib, json, sys, urllib.request
downloads = json.load(open(sys.argv[1]))["downloads"]
bad = 0
for name in ("windows", "macos_arm64", "macos_x64", "linux"):
    d = downloads[name]
    request = urllib.request.Request(d["url"], headers={"User-Agent": "release-check"})
    ok = hashlib.sha256(urllib.request.urlopen(request, timeout=300).read()).hexdigest() == d["sha256"]
    print(("OK   " if ok else "BAD  ") + name + " " + d["file"])
    bad += not ok
sys.exit(bad)
PY
echo "v$VERSION is in the auto-updater"
