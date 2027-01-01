#!/bin/sh
# Cross-built or native luna.exe must already exist. Stages 2 and 3 must match.
set -eu
cd "$(dirname "$0")/.."
seed=${1:-build/luna.exe}
mkdir -p build
stage=$(mktemp -d build/bootstrap.XXXXXXXX)
trap 'rm -f "$stage/one.exe" "$stage/two.exe" "$stage/three.exe"; rmdir "$stage"' EXIT
source_file=Sources/Driver/Windows/Main.cpp
"$seed" -O3 -march=x86-64 -I Sources "$source_file" -o "$stage/one.exe"
"$stage/one.exe" -O3 -march=x86-64 -I Sources "$source_file" -o "$stage/two.exe"
"$stage/two.exe" -O3 -march=x86-64 -I Sources "$source_file" -o "$stage/three.exe"
cmp "$stage/two.exe" "$stage/three.exe"
mv "$stage/three.exe" build/luna.exe
echo 'Verified identical Windows stage 2 and stage 3 binaries.'
