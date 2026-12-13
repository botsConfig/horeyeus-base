#!/bin/sh
# Regenerates the symbol tables (sym_*.go) of the only standard packages scripts may import.
# Run after changing the Go toolchain or yaegi. Needs no network.
set -eu
cd "$(dirname "$0")"
export GOPROXY=off GOTOOLCHAIN=local GOFLAGS=-mod=mod
rm -f sym_*.go
tool=$(mktemp -d)
trap 'rm -rf "$tool"' EXIT
go build -buildvcs=false -o "$tool/yaegi" github.com/traefik/yaegi/cmd/yaegi
for p in fmt strings strconv math time sort encoding/json; do
	"$tool/yaegi" extract -name main "$p"
	f=$(echo "$p" | tr / -)
	f=$(ls "$f".go go*_"$(echo "$p" | tr / _)".go 2>/dev/null | head -1)
	sed '/^\/\/go:build /d; /^\/\/ +build /d' "$f" > "sym_$(echo "$p" | tr / _).go"
	rm "$f"
done
gofmt -w sym_*.go
