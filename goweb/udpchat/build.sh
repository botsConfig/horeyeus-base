#!/bin/sh
# Builds chatd, horeyeus-udp and app.wasm into ./out.
set -eu
cd "$(dirname "$0")"
mkdir -p out
export CGO_ENABLED=0
go build -buildvcs=false -trimpath -ldflags="-s -w" -o out/chatd ./cmd/chatd
go build -buildvcs=false -trimpath -ldflags="-s -w" -o out/horeyeus-udp ./cmd/horeyeus-udp
GOOS=js GOARCH=wasm go build -buildvcs=false -trimpath -ldflags="-s -w" -o out/app.wasm ./cmd/app
# The browser needs the loader from the same Go version to run app.wasm.
cp "$(go env GOROOT)/lib/wasm/wasm_exec.js" out/
ls -l out
