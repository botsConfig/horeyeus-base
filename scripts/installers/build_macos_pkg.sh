#!/usr/bin/env bash
# Builds a native macOS Apple Installer Wizard (.pkg) using pkgbuild + productbuild.
# Usage:
#   ./build_macos_pkg.sh <AppDisplayName> <AppBundlePath> <BundleId> <Version> <LicensePath> <OutputPkgPath>
set -euo pipefail

APP_NAME="$1"
APP_BUNDLE="$2"
BUNDLE_ID="$3"
VERSION="$4"
LICENSE_FILE="$5"
OUT_PKG="$6"

WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT

STAGE="$WORK/root/Applications"
RES="$WORK/resources"
mkdir -p "$STAGE" "$RES"

cp -R "$APP_BUNDLE" "$STAGE/"
cp "$LICENSE_FILE" "$RES/LICENSE.txt"

cat > "$RES/welcome.html" <<HTML
<!doctype html>
<html>
<head><meta charset="utf-8"><style>
body { font-family: -apple-system, BlinkMacSystemFont, "SF Mono", Menlo, monospace; font-size: 13px; color: #111; line-height: 1.5; padding: 12px; }
h1 { font-size: 20px; margin-bottom: 6px; }
.tag { display: inline-block; background: #111; color: #FFD400; padding: 2px 8px; font-weight: bold; font-size: 11px; }
</style></head>
<body>
  <h1>${APP_NAME}</h1>
  <div class="tag">by roman a. s. arco // v${VERSION}</div>
  <p>This installer wizard will install <strong>${APP_NAME}</strong> into your <strong>/Applications</strong> folder.</p>
  <ul>
    <li>Native C++20 Cocoa + WKWebView browser (100% free &amp; zero built-in AI)</li>
    <li>Built-in Auto-Updating Launcher (SHA-256 verified updates)</li>
    <li>7+ Shareable Themes, Auto-Delete Cache on Close &amp; Opt-In Privacy Shield</li>
  </ul>
  <p>On first launch a <strong>reskin chooser</strong> lets you pick which looks to install (Original is always included), choose the one to use now, and optionally cast an anonymous vote. Nothing is sent unless you tick the vote box and press the button. You can switch reskins any time in Settings.</p>
  <p>Click <strong>Continue</strong> to review the license and complete installation.</p>
</body>
</html>
HTML

COMP_PKG="$WORK/component.pkg"
# pkgbuild marks bundles relocatable by default: Installer then "updates" any
# other copy with the same bundle ID (e.g. in Downloads) and nothing appears in
# /Applications. Pin the install location.
pkgbuild --analyze --root "$WORK/root" "$WORK/component.plist"
/usr/libexec/PlistBuddy -c "Set :0:BundleIsRelocatable false" "$WORK/component.plist"
# A reinstall starts clean: drop every installed copy of the program, including the one the
# auto-updater downloaded (it would otherwise keep running instead of the new install).
# Bookmarks, passwords and settings stay.
mkdir -p "$WORK/scripts"
cat > "$WORK/scripts/preinstall" <<'SH'
#!/bin/bash
pkill -x horeyeus-launcher
pkill -x horeyeus-base
rm -rf "/Applications/HOR EYE US.app" "/Applications/Prowseir.app"
user="$(stat -f %Su /dev/console)"
if [ -n "$user" ] && [ "$user" != root ]; then
  home="$(dscl . -read "/Users/$user" NFSHomeDirectory | sed 's/^NFSHomeDirectory: //')"
  if [ -n "$home" ]; then
    data="$home/Library/Application Support/horeyeus-base"
    rm -rf "$home/Applications/HOR EYE US.app" "$home/Applications/Prowseir.app" \
      "$data/app" "$data/app.staging" "$data/app.backup" "$data/updates" "$data/installed_version.ini"
  fi
fi
exit 0
SH
chmod 755 "$WORK/scripts/preinstall"
pkgbuild \
  --scripts "$WORK/scripts" \
  --root "$WORK/root" \
  --component-plist "$WORK/component.plist" \
  --identifier "$BUNDLE_ID" \
  --version "$VERSION" \
  --install-location "/" \
  "$COMP_PKG"

cat > "$WORK/Distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="2">
  <title>${APP_NAME}</title>
  <organization>org.horeyeus</organization>
  <domains enable_anywhere="false" enable_currentUserHome="false" enable_localSystem="true"/>
  <options customize="never" require-scripts="false" hostArchitectures="arm64,x86_64"/>
  <welcome file="welcome.html" mime-type="text/html"/>
  <license file="LICENSE.txt" mime-type="text/plain"/>
  <choices-outline>
    <line choice="default"/>
  </choices-outline>
  <choice id="default" title="${APP_NAME}">
    <pkg-ref id="${BUNDLE_ID}"/>
  </choice>
  <pkg-ref id="${BUNDLE_ID}" version="${VERSION}" onConclusion="none">component.pkg</pkg-ref>
</installer-gui-script>
XML

mkdir -p "$(dirname "$OUT_PKG")"
productbuild \
  --distribution "$WORK/Distribution.xml" \
  --resources "$RES" \
  --package-path "$WORK" \
  "$OUT_PKG"

echo "Built macOS Install Wizard: $OUT_PKG"
