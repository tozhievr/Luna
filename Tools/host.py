"""Build the Linux ELF driver without the NextOS bootstrap compiler."""
import os
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parents[1]
SOURCES = ROOT / 'Sources'
LINUX = SOURCES / 'Driver/Linux'
BUILD = ROOT / 'build'
IMPORT = re.compile(r'^(?:export )?import ([\w.]+);$', re.M)


def assemble(entry=None):
    if entry is None:
        subprocess.run(['sh', 'Tools/version.sh'], cwd=ROOT, check=True)
        entry = LINUX / 'Main.cpp'
    roots = (LINUX, SOURCES, ROOT / 'SDK/NextOS/ABI/Sources', ROOT / 'SDK/NextOS/Contracts/Sources',
             ROOT / 'SDK/Luna', ROOT / 'SDK/Linux')
    seen = set()
    parts = []

    def visit(path):
        if path in seen:
            return
        seen.add(path)
        source = path.read_text()
        for name in IMPORT.findall(source):
            relative = Path(*name.split('.')).with_suffix('.ixx')
            for root in roots:
                if (root / relative).is_file():
                    visit(root / relative)
                    break
            else:
                raise FileNotFoundError(f'{path}: unresolved module {name}')
        parts.append(f'#line 1 "{path.relative_to(ROOT)}"')
        parts.append(IMPORT.sub('', source).replace('export namespace', 'namespace'))

    visit(entry)
    return '\n'.join(parts)


def main():
    BUILD.mkdir(exist_ok=True)
    source = BUILD / 'native.cpp'
    source.write_text(assemble())
    subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++23', '-O2', source, LINUX / 'Seed.cpp',
                    '-o', BUILD / 'seed'], check=True)
    subprocess.run(['sh', 'Tools/selfhost.sh', 'build/seed'], cwd=ROOT, check=True)


if __name__ == '__main__':
    main()
