#!/bin/sh
# Only the seed, the sources and ordinary POSIX file utilities are needed.
set -eu
cd "$(dirname "$0")/.."
seed=${1:-build/luna}
mkdir -p build
stage=$(mktemp -d build/bootstrap.XXXXXXXX)
trap 'rm -f "$stage/one" "$stage/two" "$stage/three"; rmdir "$stage"' EXIT
source_file=Sources/Driver/Linux/Main.cpp
"$seed" -O3 -I Sources "$source_file" -o "$stage/one"
"$stage/one" -O3 -I Sources "$source_file" -o "$stage/two"
"$stage/two" -O3 -I Sources "$source_file" -o "$stage/three"
cmp "$stage/two" "$stage/three"
mv "$stage/three" build/luna
echo 'Verified identical stage 2 and stage 3 binaries.'
