#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
base="$HOME/interception/Projects/Frameworks"
if test -d SDK/Frameworks/SEAL/Sources; then base=SDK/Frameworks; fi
sdk=${SEAL_SOURCES:-"$base/SEAL/Sources"}
crypto=${CRYPTOGRAPHY_SOURCES:-"$sdk/../../Cryptography/Sources"}
mkdir -p build
build/luna -O3 -I "$sdk" -I "$crypto" -I SDK/Linux Tests/seal/Verify.cpp -o build/seal-verify
