"""Run the in-tree C++26/29 checks or a separately supplied LunaTests suite."""
import argparse
from collections import Counter
import csv
from pathlib import Path
import subprocess
import sys
import tempfile

from .build import prepare_stack
from .config import COMPILER, STDLIB, WORKROOT


def run_suite(revision, suite, output, include_library, library_only):
    with tempfile.TemporaryDirectory(prefix='luna-coverage-') as directory:
        command = [
            sys.executable, suite / 'run.py', '--driver', 'luna', '--native',
            '--cxx', COMPILER.resolve(), '--jobs', '1' if include_library or library_only else '4',
            '--flag=--target=linux', f'--flag=--stdlib-dir={STDLIB}',
            f'--flag=-I{WORKROOT / "SDK/Linux"}',
            f'--flag=-I{WORKROOT / "SDK/NextOS/ABI/Sources"}',
            f'--flag=-I{WORKROOT / "SDK/NextOS/Contracts/Sources"}',
            '--std', str(revision), f'--flag=--std={revision}',
            '--timeout', '240', '--out', directory,
        ]
        if library_only:
            command.extend(['--filter', '^luna_std/'])
        elif not include_library:
            command.extend(['--filter', '^(?!luna_std/)'])
        result = subprocess.run(command, cwd=suite.parent)
        report = Path(directory) / 'results.csv'
        if result.returncode not in (0, 1) or not report.is_file():
            raise RuntimeError(f'LunaTests failed for C++{revision}')
        with report.open(encoding='utf-8-sig') as stream:
            rows = list(csv.DictReader(stream))
    if not any(row['status'] == 'PASS' for row in rows):
        raise RuntimeError(f'No successful tests for C++{revision}')
    output.mkdir(parents=True, exist_ok=True)
    prefix = 'luna_std' if library_only else 'luna'
    with (output / f'{prefix}{revision}.tsv').open('w', encoding='utf-8', newline='') as stream:
        writer = csv.DictWriter(stream, ['id', 'status', 'stage', 'reason'],
                                delimiter='\t', extrasaction='ignore', lineterminator='\n')
        writer.writeheader()
        writer.writerows(rows)
    print(f'C++{revision}', dict(Counter(row['status'] for row in rows)), flush=True)
    return result.returncode


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--suite', type=Path, help='external directory containing run.py and manifest.json')
    parser.add_argument('--out', type=Path, default=WORKROOT / 'build/Coverage',
                        help='external report directory (default build/Coverage)')
    selection = parser.add_mutually_exclusive_group()
    selection.add_argument('--library-only', action='store_true', help='only run standard library tests')
    selection.add_argument('--include-library', action='store_true', help='include standard library tests')
    args = parser.parse_args()
    prepare_stack()
    if not args.suite:
        if not args.library_only:
            from .check_language import check
            with tempfile.TemporaryDirectory(prefix='luna-coverage-') as directory:
                check(Path(directory), COMPILER.resolve())
        if args.include_library or args.library_only:
            for std in (26, 29):
                subprocess.run([sys.executable, '-m', 'Tools.build', '--target', 'stdlib',
                                '--std', str(std), '--test'], check=True, cwd=WORKROOT)
        return 0
    suite = args.suite.resolve()
    for name in ('run.py', 'manifest.json'):
        if not (suite / name).is_file():
            parser.error(f'No {name} in {suite}')
    return max(run_suite(std, suite, args.out, args.include_library, args.library_only)
               for std in (26, 29))


if __name__ == '__main__':
    sys.exit(main())
