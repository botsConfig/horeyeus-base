#!/usr/bin/env bash
# Sets the release version everywhere it is written. Usage: set_version.sh 2.3.0
# Then commit, tag v2.3.0 and push the tag: CI builds, tests and delivers it to the auto-updater.
set -euo pipefail
NEW="$1"
[[ "$NEW" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "not a version: $NEW" >&2; exit 1; }
cd "$(dirname "$0")/../.."
OLD="$(sed -n 's/.*kHorEyeUsVersion = "\([^"]*\)".*/\1/p' src/updater.hpp)"
sed -i "s/${OLD//./\\.}/$NEW/g" src/updater.hpp Makefile CMakeLists.txt scripts/installers/horeyeus.iss .github/workflows/linux-beta.yml
echo "$OLD -> $NEW"
grep -n "$NEW" src/updater.hpp Makefile CMakeLists.txt scripts/installers/horeyeus.iss .github/workflows/linux-beta.yml
