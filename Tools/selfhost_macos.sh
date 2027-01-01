#!/bin/sh
# The Darwin driver is an x86-64 Mach-O image. Apple Silicon runners use Rosetta.
set -eu
cd "$(dirname "$0")/.."
seed=${1:-build/luna-darwin}
run=${LUNA_RUN:-}
mkdir -p build
stage=$(mktemp -d build/bootstrap.XXXXXXXX)
trap 'rm -f "$stage/one" "$stage/two" "$stage/three"; rmdir "$stage"' EXIT
source_file=Sources/Driver/MacOS/Main.cpp
$run "$seed" -O3 -march=x86-64 -I Sources "$source_file" -o "$stage/one"
chmod +x "$stage/one"
$run "$stage/one" -O3 -march=x86-64 -I Sources "$source_file" -o "$stage/two"
chmod +x "$stage/two"
$run "$stage/two" -O3 -march=x86-64 -I Sources "$source_file" -o "$stage/three"
cmp "$stage/two" "$stage/three"
mv "$stage/three" build/luna-darwin
echo 'Verified identical macOS stage 2 and stage 3 binaries.'
