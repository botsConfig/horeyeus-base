#!/usr/bin/env python3
# Writes dist/manifest.json for the self-updater from the APKs build_android.sh put in dist/.
# The app reads https://horeyeus.com/prowseir/android/manifest.json and takes the entry for the phone's
# ABI; the APK addresses are relative to the manifest, so dist/ is uploaded as it is. by roman a. s. arco
import hashlib, json, os, re, sys

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
gradle = open(os.path.join(root, "app", "build.gradle.kts"), encoding="utf-8").read()
version = re.search(r'versionName = "([^"]+)"', gradle).group(1)
code = int(re.search(r"versionCode = (\d+)", gradle).group(1))
notes_file = os.path.join(root, "release_notes.txt")
notes = open(notes_file, encoding="utf-8").read().strip() if os.path.exists(notes_file) else ""

abis = {}
for abi in ("arm64-v8a", "armeabi-v7a", "x86_64"):
    name = f"Prowseir-android-{version}-{abi}.apk"
    path = os.path.join(root, "dist", name)
    if not os.path.exists(path):
        continue
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    abis[abi] = {"sha256": h.hexdigest(), "size": os.path.getsize(path), "url": name}

if not abis:
    sys.exit(f"no Prowseir-android-{version}-*.apk in dist/; run build_android.sh first")
first = abis.get("arm64-v8a") or next(iter(abis.values()))
manifest = {"version": version, "versionCode": code, "notes": notes, **first, "abis": abis}
out = os.path.join(root, "dist", "manifest.json")
with open(out, "w", encoding="utf-8") as f:
    json.dump(manifest, f, indent=2)
    f.write("\n")
print(f"dist/manifest.json  {version} (code {code}), {', '.join(abis)}")
