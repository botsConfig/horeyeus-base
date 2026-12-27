#!/usr/bin/env bash
# Installs the built macOS .pkg on a clean machine and checks that it really works:
# fresh install, page load with JavaScript, built-in pages, and the upgrade from the public release.
# Usage: smoke_macos.sh <new.pkg> <new-update.tar.gz> <macos-arm64|macos-x64> <version>
set -u
NEW="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
UPDATE="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"; OS_QUERY="$3"; VERSION="$4"
OUT="$PWD/smoke-out"; WEB="$(mktemp -d)"; mkdir -p "$OUT"
APP="/Applications/PEROW.app"; BIN="$APP/Contents/MacOS"
# The profile folder, and the one releases before the rename used.
DATA="$HOME/Library/Application Support/perow"
OLD_DATA="$HOME/Library/Application Support/horeyeus-base"
URL="http://127.0.0.1:8765/page.html"
FAILED=0

printf '%s' '<!doctype html><meta charset="utf-8"><title>PEROW-SMOKE</title><h1>PEROW smoke page</h1><p id="r" style="font-size:40px">JavaScript did not run</p><script>document.getElementById("r").textContent="JavaScript ran: "+(6*7);fetch("/js-ok?v="+(6*7))</script>' > "$WEB/page.html"
python3 -u -m http.server 8765 --bind 127.0.0.1 --directory "$WEB" > "$OUT/server.log" 2>&1 &
SERVER=$!
trap 'stop_all; kill $SERVER' EXIT

check() { if [ "$2" = 0 ]; then echo "PASS  $1"; else echo "FAIL  $1"; FAILED=$((FAILED+1)); fi; }
hits() { grep -c 'GET /js-ok' "$OUT/server.log"; }
alive() { pgrep -x perow >/dev/null; }
shot() { screencapture -x "$OUT/$1.png" || echo "no screenshot for $1"; }
# Skips the first-run "Choose your look" screen, which would cover every page.
# seed [data folder]
seed() { local d="${1:-$DATA}"; mkdir -p "$d"; printf 'installed=classic\nactive=classic\nvote=0\n' > "$d/reskins.seed"; }
wait_hit() { for _ in $(seq 1 45); do [ "$(hits)" -gt "$1" ] && return; sleep 2; done; }
stop_all() { for p in perow perow-launcher horeyeus-base horeyeus-launcher Installer; do pkill -x "$p"; done; sleep 3; }

# Fresh install of the new build
seed
sudo installer -pkg "$NEW" -target /; check "installer exit 0" $?
[ -x "$BIN/perow-launcher" ] && [ -f "$APP/Contents/Resources/AppIcon.icns" ]; check "app and icon are in /Applications" $?
pkgutil --expand "$NEW" "$WEB/expanded"
! sed -n '/<relocate>/,/<\/relocate>/p' "$WEB/expanded/component.pkg/PackageInfo" | grep -q '<bundle '; check "installer is not relocatable" $?
ver="$("$BIN/perow-launcher" --version)"
echo "$ver" | grep -qF "$VERSION"; check "version is $VERSION (got $ver)" $?

# Real first launch: no settings yet, started like a double-click.
rm -rf "$DATA"; sw_vers
open "$APP"; sleep 40
alive; check "00-first-run: browser running on a brand-new install" $?
shot 00-first-run; stop_all
seed

before=$(hits); "$BIN/perow" "$URL" > "$OUT/base.log" 2>&1 &
wait_hit "$before"; sleep 8
[ "$(hits)" -gt "$before" ]; check "01-page: page loaded and JavaScript ran" $?
alive; check "01-page: browser still running" $?
shot 01-page; stop_all

open "$APP"; sleep 40          # as a double-click: the launcher checks for an update, then starts the browser
alive; check "02-open-app: browser running after a double-click start" $?
shot 02-open-app; stop_all

for page in home settings extensions passkeys; do
  "$BIN/perow" "perow://$page/" > "$OUT/$page.log" 2>&1 &
  sleep 20
  alive; check "built-in $page: browser still running" $?
  shot "03-$page"; stop_all
done

"$BIN/perow" "https://example.com/" > "$OUT/https.log" 2>&1 &
sleep 25
alive; check "https site: browser still running" $?
shot 03-https; stop_all

# Upgrade: the public release updating itself to this build, the way the app icon starts it
sudo rm -rf "$APP"; sudo pkgutil --forget org.horeyeus.base >/dev/null 2>&1; rm -rf "$DATA" "$OLD_DATA"
curl -fsSL --retry 3 -o "$WEB/old.pkg" "https://horeyeus.com/api/download?edition=base&os=$OS_QUERY"
sudo installer -pkg "$WEB/old.pkg" -target /; check "public release installs" $?
# Earlier releases are "Prowseir.app" (before 2.3.0 "HOR EYE US.app"); the launcher update keeps that bundle.
NEW_APP="$APP"
for name in "PEROW.app" "Prowseir.app" "HOR EYE US.app"; do
  if [ -d "/Applications/$name" ]; then APP="/Applications/$name"; break; fi
done
BIN="$APP/Contents/MacOS"
# The public release has the earlier program and folder names until this build is the public one.
LAUNCHER="$BIN/perow-launcher"; PUBLIC_DATA="$DATA"
if [ ! -x "$LAUNCHER" ]; then LAUNCHER="$BIN/horeyeus-launcher"; PUBLIC_DATA="$OLD_DATA"; fi
echo "public release installed: $("$LAUNCHER" --version)"
seed "$PUBLIC_DATA"
key=macos_arm64; [ "$OS_QUERY" = macos-x64 ] && key=macos_x64
# Served under the name the public release API gives the package, which keeps its earlier spelling.
name="Horeyeus-Base-macOS-${OS_QUERY#macos-}.tar.gz"; name="${name/x64/x86_64}"; cp "$UPDATE" "$WEB/$name"
sha=$(shasum -a 256 "$UPDATE" | cut -d' ' -f1)
printf '{"version":"%s","downloads":{"%s":{"version":"%s","file":"%s","sha256":"%s","url":"http://127.0.0.1:8765/%s"}}}' \
  "$VERSION" "$key" "$VERSION" "$name" "$sha" "$name" > "$WEB/releases.json"
before=$(hits)
"$LAUNCHER" --manifest-url http://127.0.0.1:8765/releases.json "$URL" > "$OUT/upgrade.log" 2>&1 &
wait_hit "$before"; sleep 8
cat "$OUT/upgrade.log"
[ "$(hits)" -gt "$before" ]; check "upgrade: browser opened the page" $?
now="$("$LAUNCHER" --version)"; echo "$now" | grep -qF "$VERSION"; check "upgrade: version is $VERSION (got $now)" $?
pgrep -fl 'perow|horeyeus-base'
pgrep -f "Application Support/${PUBLIC_DATA##*/}/app/" >/dev/null; check "upgrade: the updated app is what runs" $?
shot 04-upgrade; stop_all

open "$APP"; sleep 40   # the next double-click after an upgrade
pgrep -f "Application Support/${PUBLIC_DATA##*/}/app/" >/dev/null; check "after upgrade: app icon starts the updated app" $?
shot 05-reopen; stop_all

# Reinstall over an existing, auto-updated install: old program files go, user data stays
sudo touch "$APP/Contents/stale"; echo keep > "$DATA/user-data-marker"
[ -d "$PUBLIC_DATA/app" ]; check "reinstall: an updater copy exists beforehand" $?
sudo installer -pkg "$NEW" -target /; check "reinstall: installer exit 0" $?
OLD_APP="$APP"; APP="$NEW_APP"; BIN="$APP/Contents/MacOS"
[ ! -e "$OLD_APP/Contents/stale" ] && [ -x "$BIN/perow-launcher" ]; check "reinstall: app replaced" $?
[ ! -e "$PUBLIC_DATA/app" ] && [ ! -e "$PUBLIC_DATA/installed_version.ini" ]; check "reinstall: updater copy removed" $?
[ -f "$DATA/user-data-marker" ]; check "reinstall: user data kept" $?
# Nothing under an earlier name is left: no app bundle, and no program or asset file in the app.
left="$(for name in "Prowseir.app" "HOR EYE US.app" "Prowseir Base.app"; do
          ls -d "/Applications/$name" "$HOME/Applications/$name" 2>/dev/null
        done
        find "$APP" \( -name 'horeyeus-base*' -o -name 'horeyeus-launcher*' -o -iname 'prowseir*' \
          -o -name 'horeyeus*.png' -o -name 'horeyeus*.svg' -o -name 'horeyeus*.ico' \))"
[ -z "$left" ]; check "upgrade: no app, program or asset with an earlier name is left (${left:-none})" $?
open "$APP"; sleep 40
alive; check "reinstall: browser starts" $?
stop_all

[ $FAILED = 0 ] && echo "all checks passed" || { echo "$FAILED check(s) failed"; exit 1; }
