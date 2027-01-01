#!/usr/bin/env python3
"""Configure, build and check the Luna language server."""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "language-server"
SERVER = BUILD / "luna-ls"
WORKER = BUILD / "luna-ls-worker"


def run(command: list[str]) -> None:
    print("+", " ".join(command), flush=True)
    subprocess.run(command, cwd=ROOT, check=True)


def configure() -> None:
    run(["cmake", "--preset", "language-server"])


def build() -> None:
    configure()
    run(["cmake", "--build", "--preset", "language-server",
         "--target", "luna_ls_server", "luna_ls_worker",
         "test_core", "test_nav", "test_skeleton", "test_server"])


def test() -> None:
    build()
    run(["ctest", "--preset", "language-server"])
    run(["python3", str(ROOT / "Tests/Integration/cppls_stdlib.py"),
         str(SERVER), str(WORKER), str(ROOT / "SDK/Luna")])


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=["configure", "build", "test"],
                        nargs="?", default="build")
    args = parser.parse_args()
    if args.action == "configure":
        configure()
    elif args.action == "build":
        build()
    else:
        test()


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
