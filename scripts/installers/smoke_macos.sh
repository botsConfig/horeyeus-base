#!/usr/bin/env bash
# Installs the built macOS .pkg on a clean machine and checks that it really works:
# fresh install, page load with JavaScript, built-in pages, and the upgrade from the public release.
# Usage: smoke_macos.sh <new.pkg> <macos-arm64|macos-x64> <version>
set -u
NEW="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"; OS_QUERY="$2"; VERSION="$3"
OUT="$PWD/smoke-out"; WEB="$(mktemp -d)"; mkdir -p "$OUT"
APP="/Applications/HOR EYE US.app"; BIN="$APP/Contents/MacOS"
DATA="$HOME/Library/Application Support/horeyeus-base"
URL="http://127.0.0.1:8765/page.html"
FAILED=0

printf '%s' '<!doctype html><meta charset="utf-8"><title>HOREYEUS-SMOKE</title><h1>HOR EYE US smoke page</h1><p id="r" style="font-size:40px">JavaScript did not run</p><script>document.getElementById("r").textContent="JavaScript ran: "+(6*7);fetch("/js-ok?v="+(6*7))</script>' > "$WEB/page.html"
python3 -u -m http.server 8765 --bind 127.0.0.1 --directory "$WEB" > "$OUT/server.log" 2>&1 &
SERVER=$!
trap 'pkill -x horeyeus-base; pkill -x horeyeus-launcher; kill $SERVER' EXIT

check() { if [ "$2" = 0 ]; then echo "PASS  $1"; else echo "FAIL  $1"; FAILED=$((FAILED+1)); fi; }
hits() { grep -c 'GET /js-ok' "$OUT/server.log"; }
alive() { pgrep -x horeyeus-base >/dev/null; }
shot() { screencapture -x "$OUT/$1.png" || echo "no screenshot for $1"; }
stop_all() { pkill -x horeyeus-base; pkill -x horeyeus-launcher; pkill -x Installer; sleep 3; }

# Fresh install of the new build
sudo installer -pkg "$NEW" -target /; check "installer exit 0" $?
ver="$("$BIN/horeyeus-launcher" --version)"
echo "$ver" | grep -qF "$VERSION"; check "version is $VERSION (got $ver)" $?

before=$(hits); "$BIN/horeyeus-base" "$URL" > "$OUT/base.log" 2>&1 &
sleep 30
[ "$(hits)" -gt "$before" ]; check "01-page: page loaded and JavaScript ran" $?
alive; check "01-page: browser still running" $?
shot 01-page; stop_all

open "$APP"; sleep 40          # as a double-click: the launcher checks for an update, then starts the browser
alive; check "02-open-app: browser running after a double-click start" $?
shot 02-open-app; stop_all

for page in home settings extensions passkeys; do
  "$BIN/horeyeus-base" "horeyeus://$page/" > "$OUT/$page.log" 2>&1 &
  sleep 20
  alive; check "built-in $page: browser still running" $?
  shot "03-$page"; stop_all
done

"$BIN/horeyeus-base" "https://example.com/" > "$OUT/https.log" 2>&1 &
sleep 25
alive; check "https site: browser still running" $?
shot 03-https; stop_all

# Upgrade: the public release updating itself to this build, the way the app icon starts it
sudo rm -rf "$APP"; sudo pkgutil --forget org.horeyeus.base >/dev/null 2>&1; rm -rf "$DATA"
curl -fsSL --retry 3 -o "$WEB/old.pkg" "https://horeyeus.com/api/download?edition=base&os=$OS_QUERY"
sudo installer -pkg "$WEB/old.pkg" -target /; check "public release installs" $?
echo "public release installed: $("$BIN/horeyeus-launcher" --version)"
key=macos_arm64; [ "$OS_QUERY" = macos-x64 ] && key=macos_x64
cp "$NEW" "$WEB/$(basename "$NEW")"
sha=$(shasum -a 256 "$NEW" | cut -d' ' -f1)
printf '{"version":"%s","downloads":{"%s":{"version":"%s","file":"%s","sha256":"%s","url":"http://127.0.0.1:8765/%s"}}}' \
  "$VERSION" "$key" "$VERSION" "$(basename "$NEW")" "$sha" "$(basename "$NEW")" > "$WEB/releases.json"
before=$(hits)
"$BIN/horeyeus-launcher" --manifest-url http://127.0.0.1:8765/releases.json "$URL" > "$OUT/upgrade.log" 2>&1 &
sleep 45
shot 04-upgrade
cat "$OUT/upgrade.log"
[ "$(hits)" -gt "$before" ]; check "upgrade: browser opened the page afterwards" $?
now="$("$BIN/horeyeus-launcher" --version)"; echo "version after update start: $now"
pgrep -fl Installer
pkgs=$(find "${TMPDIR:-/tmp}" /tmp "$DATA" -name 'horeyeus-upd-*' -o -name '*.pkg' -path '*horeyeus*' 2>/dev/null)
echo "downloaded package left on disk: ${pkgs:-none}"
new_installed=1; echo "$now" | grep -qF "$VERSION" && new_installed=0
if [ $new_installed != 0 ]; then
  [ -n "$pkgs" ]; check "upgrade: the opened installer still has its package file" $?
fi

[ $FAILED = 0 ] && echo "all checks passed" || { echo "$FAILED check(s) failed"; exit 1; }
