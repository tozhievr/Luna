"""Run both language profiles against recode and publish comparable results."""
import argparse
import csv
from collections import Counter
from pathlib import Path
import subprocess
import sys
import tempfile

from .build import prepare_stack
from .config import COMPILER, STDLIB, WORKROOT

PROJECT = WORKROOT.parent / 'lunacpp'


def run(revision, include_library, library_only):
    with tempfile.TemporaryDirectory() as directory:
        command = [
            sys.executable, 'luna-tests/run.py', '--driver', 'luna',
            '--cxx', COMPILER.resolve(), '--jobs', '1' if include_library or library_only else '2',
            '--flag=--target=linux', f'--flag=--stdlib-dir={STDLIB}',
            '--std', str(revision), f'--flag=--std={revision}',
            '--timeout', '240', '--out', directory,
        ]
        if library_only:
            command.extend(['--filter', '^luna_std/'])
        elif not include_library:
            command.extend(['--filter', '^(?!luna_std/)'])
        result = subprocess.run(command, cwd=PROJECT)
        report = Path(directory) / 'results.csv'
        if result.returncode not in (0, 1) or not report.exists():
            raise RuntimeError(f'LunaTests failed for C++{revision}')
        with report.open(encoding='utf-8-sig') as stream:
            rows = list(csv.DictReader(stream))
    if not rows or not any(row['status'] == 'PASS' for row in rows):
        raise RuntimeError('No successful Tests')
    target = WORKROOT / ('build' if include_library else 'Documentations')
    target.mkdir(exist_ok=True)
    prefix = 'luna_std' if library_only else 'luna'
    with (target / f'{prefix}{revision}.tsv').open('w', encoding='utf-8', newline='') as stream:
        writer = csv.DictWriter(stream, ['id', 'status', 'stage', 'reason'],
                                delimiter='\t', extrasaction='ignore', lineterminator='\n')
        writer.writeheader()
        writer.writerows(rows)
    print(f'C++{revision}', dict(Counter(row['status'] for row in rows)))
    return result.returncode


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument('--library-only', action='store_true',
                           help='only run luna_std and write reports to Documentations/')
    selection.add_argument('--include-library', action='store_true',
                           help='include slower luna_std tests and write reports to build/')
    args = parser.parse_args()
    prepare_stack()
    sys.exit(max(run(std, args.include_library, args.library_only) for std in (26, 29)))
