#!/usr/bin/env python3
"""Build Luna LS, pack the VS Code extension and collect delivery files."""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / "build" / "language-server"
VSCODE = ROOT / "vscode"
VERSION = (ROOT / "VERSION").read_text().strip()


def run(command: list[str], cwd: Path | None = None) -> None:
    print("+", " ".join(command), flush=True)
    subprocess.run(command, cwd=cwd or ROOT, check=True)


def sync_extension_version() -> None:
    package = VSCODE / "package.json"
    data = json.loads(package.read_text())
    if data.get("version") != VERSION:
        data["version"] = VERSION
        package.write_text(json.dumps(data, indent=2) + "\n")


def vsix_name() -> str:
    return f"luna-ls-{VERSION}-linux-x64.vsix"


def package(skip_tests: bool) -> Path:
    run(["python3", str(ROOT / "Tools/language_server.py"),
         "build" if skip_tests else "test"])
    sync_extension_version()
    shutil.copy2(ROOT / "LICENSE", VSCODE / "LICENSE")
    run(["npm", "ci"], cwd=VSCODE)
    run(["npm", "run", "check"], cwd=VSCODE)
    run(["npm", "run", "stage"], cwd=VSCODE)
    if not skip_tests:
        run(["npm", "test"], cwd=VSCODE)
        env = os.environ.copy()
        env["CPPLS_TEST_UTF16"] = "1"
        print("+ CPPLS_TEST_UTF16=1 npm test", flush=True)
        subprocess.run(["npm", "test"], cwd=VSCODE, check=True, env=env)
    out = ROOT / "build" / vsix_name()
    run(["npx", "vsce", "package", "--target", "linux-x64",
         "--allow-missing-repository", "-o", str(out)], cwd=VSCODE)
    return out


def install_into(destination: Path, vsix: Path) -> None:
    destination.mkdir(parents=True, exist_ok=True)
    for name in ("luna-ls", "luna-ls-worker"):
        shutil.copy2(BUILD / name, destination / name)
        (destination / name).chmod(0o755)
    shutil.copy2(vsix, destination / vsix.name)


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--skip-tests", action="store_true")
    parser.add_argument("--dest", type=Path)
    args = parser.parse_args()
    vsix = package(args.skip_tests)
    if args.dest:
        install_into(args.dest, vsix)
    print(vsix)


if __name__ == "__main__":
    try:
        main()
    except subprocess.CalledProcessError as error:
        sys.exit(error.returncode)
