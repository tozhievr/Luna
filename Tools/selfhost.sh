#!/bin/sh
# Only the seed, the sources and ordinary POSIX file utilities are needed.
set -eu
cd "$(dirname "$0")/.."
seed=${1:-build/luna}
mkdir -p build
sh Tools/version.sh
stage=$(mktemp -d build/bootstrap.XXXXXXXX)
trap 'rm -f "$stage/one" "$stage/two" "$stage/three"; rmdir "$stage"' EXIT
source_file=Sources/Driver/Linux/Main.cpp
"$seed" -O3 -I Sources "$source_file" -o "$stage/one"
"$stage/one" -O3 -I Sources "$source_file" -o "$stage/two"
"$stage/two" -O3 -I Sources "$source_file" -o "$stage/three"
cmp "$stage/two" "$stage/three"
test "$("$stage/three" --version 2>&1)" = "Luna Native $(cat VERSION) / Linux x86-64 / ELF64"
mv "$stage/three" build/luna
echo 'Verified identical stage 2 and stage 3 binaries.'
