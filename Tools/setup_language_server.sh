#!/bin/sh
# Install the Clang/LLD toolchain required to build Luna LS on CI.
set -eu

need_llvm=1
if command -v clang++ >/dev/null 2>&1; then
  major=$(clang++ -dumpversion | cut -d. -f1)
  if [ "$major" -ge 23 ]; then
    need_llvm=0
  fi
fi

if [ "$need_llvm" -eq 1 ]; then
  sudo apt-get update
  sudo apt-get install -y wget lsb-release software-properties-common gnupg ca-certificates
  wget -qO /tmp/llvm.sh https://apt.llvm.org/llvm.sh
  chmod +x /tmp/llvm.sh
  if ! sudo /tmp/llvm.sh 24; then
    sudo /tmp/llvm.sh 23
  fi
fi

if command -v clang++-24 >/dev/null 2>&1; then
  bindir=/usr/lib/llvm-24/bin
elif command -v clang++-23 >/dev/null 2>&1; then
  bindir=/usr/lib/llvm-23/bin
else
  bindir=$(dirname "$(command -v clang++)")
fi

sudo apt-get install -y ninja-build cmake lld || true

if [ -n "${GITHUB_PATH:-}" ]; then
  echo "$bindir" >> "$GITHUB_PATH"
fi
export PATH="$bindir:$PATH"
clang++ --version
cmake --version
ninja --version
