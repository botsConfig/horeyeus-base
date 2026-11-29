#!/usr/bin/env bash
# Builds the HOR EYE US Passkeys interop harness with the same compiler and flags as the
# horeyeus-base Makefile (CXX, CXXFLAGS incl. `pkg-config --cflags libcrypto`, libcrypto libs).
# Output: horeyeus-base/build/passkey_interop (build/ is git-ignored).
set -euo pipefail
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
BASE="$(cd "$HERE/../.." && pwd)"

# Ask make for the Makefile's own variables so this never drifts from the real build.
mkvar() { make -s -C "$BASE" --no-print-directory --eval 'print-var-%: ; @echo $($*)' "print-var-$1"; }
CXX="$(mkvar CXX)"
CXXFLAGS="$(mkvar CXXFLAGS)"
# Only libcrypto is needed (no GTK/WebKit); mirror the Makefile's pkg-config / -lcrypto fallback.
if pkg-config --exists libcrypto 2>/dev/null; then
  CRYPTO_LIBS="$(pkg-config --libs libcrypto)"
else
  CRYPTO_LIBS="-lcrypto"
fi

mkdir -p "$BASE/build"
set -x
$CXX $CXXFLAGS "$HERE/passkey_interop.cpp" -o "$BASE/build/passkey_interop" $CRYPTO_LIBS
