#!/usr/bin/env bash
# Installs the built macOS .pkg on a clean machine and checks that it really works:
# fresh install, page load with JavaScript, built-in pages, and the upgrade from the public release.
# Usage: smoke_macos.sh <new.pkg> <new-update.tar.gz> <macos-arm64|macos-x64> <version>
set -u
NEW="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
UPDATE="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"; OS_QUERY="$3"; VERSION="$4"
OUT="$PWD/smoke-out"; WEB="$(mktemp -d)"; mkdir -p "$OUT"
APP="/Applications/Prowseir.app"; BIN="$APP/Contents/MacOS"
DATA="$HOME/Library/Application Support/horeyeus-base"
URL="http://127.0.0.1:8765/page.html"
FAILED=0

printf '%s' '<!doctype html><meta charset="utf-8"><title>HOREYEUS-SMOKE</title><h1>Prowseir smoke page</h1><p id="r" style="font-size:40px">JavaScript did not run</p><script>document.getElementById("r").textContent="JavaScript ran: "+(6*7);fetch("/js-ok?v="+(6*7))</script>' > "$WEB/page.html"
python3 -u -m http.server 8765 --bind 127.0.0.1 --directory "$WEB" > "$OUT/server.log" 2>&1 &
SERVER=$!
trap 'pkill -x horeyeus-base; pkill -x horeyeus-launcher; kill $SERVER' EXIT

check() { if [ "$2" = 0 ]; then echo "PASS  $1"; else echo "FAIL  $1"; FAILED=$((FAILED+1)); fi; }
hits() { grep -c 'GET /js-ok' "$OUT/server.log"; }
alive() { pgrep -x horeyeus-base >/dev/null; }
shot() { screencapture -x "$OUT/$1.png" || echo "no screenshot for $1"; }
# Skips the first-run "Choose your look" screen, which would cover every page.
seed() { mkdir -p "$DATA"; printf 'installed=classic\nactive=classic\nvote=0\n' > "$DATA/reskins.seed"; }
wait_hit() { for _ in $(seq 1 45); do [ "$(hits)" -gt "$1" ] && return; sleep 2; done; }
stop_all() { pkill -x horeyeus-base; pkill -x horeyeus-launcher; pkill -x Installer; sleep 3; }

# Fresh install of the new build
seed
sudo installer -pkg "$NEW" -target /; check "installer exit 0" $?
[ -x "$BIN/horeyeus-launcher" ] && [ -f "$APP/Contents/Resources/AppIcon.icns" ]; check "app and icon are in /Applications" $?
pkgutil --expand "$NEW" "$WEB/expanded"
! sed -n '/<relocate>/,/<\/relocate>/p' "$WEB/expanded/component.pkg/PackageInfo" | grep -q '<bundle '; check "installer is not relocatable" $?
ver="$("$BIN/horeyeus-launcher" --version)"
echo "$ver" | grep -qF "$VERSION"; check "version is $VERSION (got $ver)" $?

# Real first launch: no settings yet, started like a double-click.
rm -rf "$DATA"; sw_vers
open "$APP"; sleep 40
alive; check "00-first-run: browser running on a brand-new install" $?
shot 00-first-run; stop_all
seed

before=$(hits); "$BIN/horeyeus-base" "$URL" > "$OUT/base.log" 2>&1 &
wait_hit "$before"; sleep 8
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
# Releases before 2.3.0 are "HOR EYE US.app"; the launcher update keeps that bundle.
NEW_APP="$APP"
if [ ! -d "$APP" ] && [ -d "/Applications/HOR EYE US.app" ]; then APP="/Applications/HOR EYE US.app"; BIN="$APP/Contents/MacOS"; fi
echo "public release installed: $("$BIN/horeyeus-launcher" --version)"
seed
key=macos_arm64; [ "$OS_QUERY" = macos-x64 ] && key=macos_x64
name="$(basename "$UPDATE")"; cp "$UPDATE" "$WEB/$name"
sha=$(shasum -a 256 "$UPDATE" | cut -d' ' -f1)
printf '{"version":"%s","downloads":{"%s":{"version":"%s","file":"%s","sha256":"%s","url":"http://127.0.0.1:8765/%s"}}}' \
  "$VERSION" "$key" "$VERSION" "$name" "$sha" "$name" > "$WEB/releases.json"
before=$(hits)
"$BIN/horeyeus-launcher" --manifest-url http://127.0.0.1:8765/releases.json "$URL" > "$OUT/upgrade.log" 2>&1 &
wait_hit "$before"; sleep 8
cat "$OUT/upgrade.log"
[ "$(hits)" -gt "$before" ]; check "upgrade: browser opened the page" $?
now="$("$BIN/horeyeus-launcher" --version)"; echo "$now" | grep -qF "$VERSION"; check "upgrade: version is $VERSION (got $now)" $?
pgrep -fl horeyeus-base
pgrep -f 'Application Support/horeyeus-base/app/' >/dev/null; check "upgrade: the updated app is what runs" $?
shot 04-upgrade; stop_all

open "$APP"; sleep 40   # the next double-click after an upgrade
pgrep -f 'Application Support/horeyeus-base/app/' >/dev/null; check "after upgrade: app icon starts the updated app" $?
shot 05-reopen; stop_all

# Reinstall over an existing, auto-updated install: old program files go, user data stays
sudo touch "$APP/Contents/stale"; echo keep > "$DATA/user-data-marker"
[ -d "$DATA/app" ]; check "reinstall: an updater copy exists beforehand" $?
sudo installer -pkg "$NEW" -target /; check "reinstall: installer exit 0" $?
OLD_APP="$APP"; APP="$NEW_APP"; BIN="$APP/Contents/MacOS"
[ ! -e "$OLD_APP/Contents/stale" ] && [ -x "$BIN/horeyeus-launcher" ]; check "reinstall: app replaced" $?
[ ! -e "$DATA/app" ] && [ ! -e "$DATA/installed_version.ini" ]; check "reinstall: updater copy removed" $?
[ -f "$DATA/user-data-marker" ]; check "reinstall: user data kept" $?
open "$APP"; sleep 40
alive; check "reinstall: browser starts" $?
stop_all

[ $FAILED = 0 ] && echo "all checks passed" || { echo "$FAILED check(s) failed"; exit 1; }
