#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
mkdir -p build/native
compile_driver()
{
    build/luna -O3 -I Sources -I SDK/Luna "Sources/Driver/$1.cpp" SDK/Linux/Stdio.cpp -o "build/native/$2"
}
compile_driver Skarn/Driver skarn
compile_driver Skarn/Fit fit
compile_driver Bridge/Lower lower
build/luna -O3 -I Sources -I SDK/Linux -I SDK/Luna -I SDK/NextOS/ABI/Sources \
    -I SDK/NextOS/Contracts/Sources Sources/Driver/Luna.cpp -o build/native/lunac
