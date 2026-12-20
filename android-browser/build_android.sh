#!/usr/bin/env bash
# Builds Prowseir for Android: unit tests, lint, then signed release APKs per ABI (unsigned if
# ~/.horeyeus/keys/release.env is missing). Output: dist/ (APKs + manifest.json for the self-updater).
# by roman a. s. arco
set -euo pipefail
cd "$(dirname "$0")"
export JAVA_HOME="${JAVA_HOME:-$(ls -d "$HOME"/Android/jdk-17* | head -1)}"
GRADLE="${GRADLE:-$HOME/Android/gradle-8.10.2/bin/gradle}"
echo "sdk.dir=${ANDROID_HOME:-$HOME/Android/Sdk}" > local.properties
if [ -f "$HOME/.horeyeus/keys/release.env" ]; then
    set -a; . "$HOME/.horeyeus/keys/release.env"; set +a
fi
export GRADLE_USER_HOME="${GRADLE_USER_HOME:-$HOME/cloudwork/horeyeus/horeyeus/android/.gradle-home}"
TASKS=("$@")
[ ${#TASKS[@]} -eq 0 ] && TASKS=(:app:testDebugUnitTest :app:lintRelease :app:assembleRelease)
"$GRADLE" --no-daemon -q "${TASKS[@]}"

VERSION=$(sed -n 's/.*versionName = "\(.*\)".*/\1/p' app/build.gradle.kts)
mkdir -p dist
for apk in app/build/outputs/apk/release/app-*-release*.apk; do
    [ -f "$apk" ] || continue
    abi=$(basename "$apk" | sed -E 's/^app-(.*)-release.*\.apk$/\1/')
    cp "$apk" "dist/Prowseir-android-$VERSION-$abi.apk"
    echo "dist/Prowseir-android-$VERSION-$abi.apk"
done
# The self-updater's manifest (sha256, size and address of each APK). Uploading dist/ publishes the update.
ls dist/Prowseir-android-"$VERSION"-*.apk >/dev/null 2>&1 && python3 tools/make_update_manifest.py
