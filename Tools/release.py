"""Compute the next Luna release tag from VERSION and existing git tags."""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
VERSION = ROOT / 'VERSION'


def tags():
    result = subprocess.run(['git', 'tag', '-l', 'v*'], cwd=ROOT, capture_output=True, text=True, check=True)
    return {line.strip() for line in result.stdout.splitlines() if line.strip()}


def bump(text):
    parts = [int(part) for part in text.split('.')]
    if len(parts) != 3:
        raise SystemExit('VERSION must be major.minor.patch')
    parts[2] += 1
    return '.'.join(str(part) for part in parts)


def main():
    current = VERSION.read_text().strip()
    known = tags()
    version = current if f'v{current}' not in known else bump(current)
    if '--write' in sys.argv:
        VERSION.write_text(version + '\n')
    print(version)


if __name__ == '__main__':
    main()
