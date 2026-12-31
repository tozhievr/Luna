#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
base="$HOME/interception/Projects/Frameworks"
if test -d SDK/Frameworks/SEAL/Sources; then base=SDK/Frameworks; fi
sdk=${SEAL_SOURCES:-"$base/SEAL/Sources"}
crypto=${CRYPTOGRAPHY_SOURCES:-"$sdk/../../Cryptography/Sources"}
build/luna -I Sources -I "$sdk" -I "$crypto" Sources/Driver/Linux/Seal.cpp -o build/luna-seal
