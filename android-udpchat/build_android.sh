#!/usr/bin/env bash
# Builds the Driftline Android app: Go helper for each ABI, the HTML assets from the desktop sources,
# then a signed release APK (unsigned if ~/.horeyeus/keys/release.env is missing). Output: dist/.
set -euo pipefail
cd "$(dirname "$0")"
HERE="$PWD"
UDP="$HERE/../goweb/udpchat"
LIBS="$HERE/app/src/main/jniLibs"

python3 gen_assets.py

# arm64 as a real android binary; arm and x86_64 (emulators) as static linux binaries, which Android runs
# too (the android targets for those need the NDK). DNS is not needed: the app resolves the host.
build() {  # abi goos goarch [goarm]
    mkdir -p "$LIBS/$1"
    (cd "$UDP" && GOPROXY=off GOTOOLCHAIN=local CGO_ENABLED=0 GOOS="$2" GOARCH="$3" GOARM="${4:-}" \
        go build -buildvcs=false -trimpath -ldflags="-s -w" -o "$LIBS/$1/libhoreyeusudp.so" ./cmd/horeyeus-udp)
    # The mesh node (no server, design/MESH.md), run by MeshService.
    (cd "$UDP" && GOPROXY=off GOTOOLCHAIN=local CGO_ENABLED=0 GOOS="$2" GOARCH="$3" GOARM="${4:-}" \
        go build -buildvcs=false -trimpath -ldflags="-s -w" -o "$LIBS/$1/libdriftlinenode.so" ./cmd/driftline-node)
}
# Without a server nobody sends the app: it ships inside the APK.
(cd "$UDP" && GOPROXY=off GOTOOLCHAIN=local GOOS=js GOARCH=wasm \
    go build -buildvcs=false -trimpath -ldflags="-s -w" -o "$HERE/app/src/main/assets/app.wasm" ./cmd/app)
build arm64-v8a android arm64
build armeabi-v7a linux arm 7
build x86_64 linux amd64

export JAVA_HOME="${JAVA_HOME:-$(ls -d "$HOME"/Android/jdk-17* | head -1)}"
GRADLE="${GRADLE:-$HOME/Android/gradle-8.10.2/bin/gradle}"
echo "sdk.dir=$HOME/Android/Sdk" > local.properties
if [ -f "$HOME/.horeyeus/keys/release.env" ]; then
    set -a; . "$HOME/.horeyeus/keys/release.env"; set +a
fi
GRADLE_USER_HOME="${GRADLE_USER_HOME:-$HOME/cloudwork/horeyeus/horeyeus/android/.gradle-home}" \
    "$GRADLE" --no-daemon -q :app:testDebugUnitTest :app:assembleRelease

VERSION=$(sed -n 's/.*versionName = "\(.*\)".*/\1/p' app/build.gradle.kts)
mkdir -p dist
APK=app/build/outputs/apk/release/app-release.apk
[ -f "$APK" ] || APK=app/build/outputs/apk/release/app-release-unsigned.apk
cp "$APK" "dist/Driftline-android-$VERSION.apk"
echo "dist/Driftline-android-$VERSION.apk"
