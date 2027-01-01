#!/bin/sh
# Only the seed, the sources and ordinary POSIX file utilities are needed.
set -eu
cd "$(dirname "$0")/.."
seed=${1:-build/luna}
mkdir -p build
sh Tools/version.sh
stage=$(mktemp -d build/bootstrap.XXXXXXXX)
trap 'rm -f "$stage/one" "$stage/two" "$stage/three"; rmdir "$stage"' EXIT
set -- -O3 -march=x86-64 -I Sources -I SDK/NextOS/ABI/Sources -I SDK/NextOS/Contracts/Sources Sources/Driver/Linux/Main.cpp
"$seed" "$@" -o "$stage/one"
"$stage/one" "$@" -o "$stage/two"
"$stage/two" "$@" -o "$stage/three"
cmp "$stage/two" "$stage/three"
test "$("$stage/three" --version 2>&1)" = "Luna Native $(cat VERSION) / Linux x86-64 / ELF64"
mv "$stage/three" build/luna
echo 'Verified identical stage 2 and stage 3 binaries.'
