"""Check and time the same decimal rows through Luna, libc++, libstdc++ and GHC."""
from argparse import ArgumentParser
from hashlib import sha256
import json
import os
from pathlib import Path
import platform
import shutil
import statistics
import subprocess
from tempfile import TemporaryDirectory
from time import perf_counter_ns

ROOT = Path(__file__).resolve().parents[1]
TEXT = ROOT / 'Benchmarks/Text'
MODES = {'fields': 's', 'input': 'r', 'format': 'f', 'file': 'p', 'pipe': 'p'}


def build(directory, *command):
    result = subprocess.run(command, cwd=directory, capture_output=True, timeout=240)
    if result.returncode:
        raise RuntimeError((command, result.returncode, result.stderr.decode(errors='replace')))
    return result.stdout.decode().strip()


def identify(binary):
    path = Path(shutil.which(str(binary)) or binary)
    banner = subprocess.check_output([binary, '--version'], stderr=subprocess.STDOUT, text=True, timeout=15)
    return {'version': banner.splitlines()[0], 'sha256': sha256(path.read_bytes()).hexdigest()}


def native(directory, programs, tools, label, driver, stdlib, options):
    target = directory / label
    target.mkdir()
    tools[label] = {**identify(driver), 'options': options}
    for name in ('Chars', 'Scan', 'Input', 'Output'):
        build(target, driver, '--std=29', '--runtime=linux', '--stdlib-dir=' + str(stdlib),
              '-O3', *options, '-c', TEXT / (name + '.cpp'), '-o', name + '.o')
    for parser in ('Chars', 'Scan'):
        build(target, 'gcc', '-no-pie', directory / 'Main.o', parser + '.o', 'Input.o', 'Output.o', '-o', parser)
        name = label + (' from_chars' if parser == 'Chars' else ' scan')
        programs[name] = (target / parser, ['fields'] if parser == 'Chars' else list(MODES))


def references(args, directory, programs, tools):
    flags = ['-O3', '-std=c++26', '-march=x86-64', '-fno-lto']
    sources = [TEXT / (name + '.cpp') for name in ('Chars', 'Output', 'Standard')]
    if 'clang' in args.reference:
        binary = shutil.which('clang++')
        if not binary:
            raise SystemExit('missing clang++')
        std = args.libcxx or Path(binary).resolve().parents[1] / 'share/libc++/v1/std.cppm'
        lib = Path(build(directory, binary, '-print-file-name=libc++.so')).resolve().parent
        tools['Clang'] = {**identify(binary), 'options': flags + ['-stdlib=libc++']}
        build(directory, binary, *flags, '-stdlib=libc++', '--precompile', std.resolve(), '-o', 'std.pcm')
        build(directory, binary, *flags, '-stdlib=libc++', '-fmodule-file=std=std.pcm', 'std.pcm',
              *sources, 'Main.o', '-Wl,-rpath,' + str(lib), '-o', 'Clang')
        programs['Clang libc++'] = (directory / 'Clang', list(MODES))
    if 'gcc' in args.reference:
        tools['GCC'] = {**identify('g++'), 'options': flags + ['-fmodules']}
        build(directory, 'g++', *flags, '-fmodules', '--compile-std-module', *sources, 'Main.o', '-o', 'GCC')
        programs['GCC libstdc++'] = (directory / 'GCC', list(MODES))
    if 'ghc' in args.reference:
        tools['GHC'] = {**identify(args.ghc), 'options': ['-O2']}
        build(directory, args.ghc, '-O2', '-Wall', '-Werror', '-outputdir', 'Haskell',
              TEXT / 'Main.hs', '-o', 'GHC')
        programs['GHC ByteString'] = (directory / 'GHC', list(MODES))


def inputs(directory, n):
    rows = bytearray()
    read = formatted = 0
    for i in range(n):
        a, b = i % 20001 - 10000, (i * 73 + 19) % 100003
        row = f'{a} {b}'.encode()
        rows.extend(row + b'\n')
        read += 3 * a + b
        formatted += 257 * len(row) + row[-1]
    path = directory / 'rows'
    path.write_bytes(rows)
    check = f'{read}\n'.encode()
    return path, {'fields': check, 'input': check, 'format': f'{formatted}\n'.encode(),
                  'file': rows, 'pipe': rows}


def run(binary, task, n, path, expected):
    output = path.with_name('output')
    command = [binary, MODES[task], str(n)]
    with path.open('rb') as src, output.open('wb+') as dst:
        pipe = task == 'pipe'
        # A stderr pipe also makes the wait event-driven when stdout is a file.
        start = perf_counter_ns()
        proc = subprocess.run(command, stdin=src, stdout=subprocess.PIPE if pipe else dst,
                              stderr=subprocess.PIPE, timeout=90)
        elapsed = perf_counter_ns() - start
        dst.seek(0)
        result = proc.stdout if pipe else dst.read()
    if proc.returncode or proc.stderr or result != expected[task]:
        raise ValueError((command, task, proc.returncode, proc.stderr[:200], result[:80], expected[task][:80]))
    return elapsed


def measure(directory, args, programs, report):
    pairs = [(name, task) for name, (_, tasks) in programs.items() for task in tasks]
    report['checks'] = 0
    for n in (0, 1, 17, 4097, 20001, args.rows):
        path, expected = inputs(directory, n)
        for name, task in pairs:
            run(programs[name][0], task, n, path, expected)
            report['checks'] += 1
    print('PASS', report['checks'], 'checks across', len(pairs), 'paths', flush=True)
    if args.check:
        return
    report['input_sha256'] = sha256(expected['file']).hexdigest()
    samples = report['samples'] = []
    for index in range(args.rounds):
        for i, task in enumerate(MODES):
            names = [name for name, case in pairs if task == case]
            if index // len(names) % 2:
                names.reverse()
            shift = (index + i) % len(names)
            for name in names[shift:] + names[:shift]:
                duration = run(programs[name][0], task, args.rows, path, expected)
                samples.append(dict(round=index, name=name, task=task, ns=duration))
    print('nanoseconds per row, median [Q1, Q3]')
    for name, task in pairs:
        times = [v['ns'] / args.rows for v in samples if v['name'] == name and v['task'] == task]
        low, median, high = statistics.quantiles(times, n=4, method='inclusive') if len(times) > 1 else times * 3
        print(f'{name:19} {task:8} {median:8.2f} [{low:.2f}, {high:.2f}]')


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'SDK/Luna')
    parser.add_argument('--before', type=Path, help='directory containing luna and SDK/Luna for the earlier build')
    parser.add_argument('--reference', choices=('clang', 'gcc', 'ghc'), action='append', default=[])
    parser.add_argument('--libcxx', type=Path, help='libc++ std.cppm')
    parser.add_argument('--ghc', default='ghc')
    parser.add_argument('--cpu', type=int)
    parser.add_argument('--rows', type=int, default=65536)
    parser.add_argument('--rounds', type=int, default=11)
    parser.add_argument('--check', action='store_true')
    parser.add_argument('--output', type=Path)
    args = parser.parse_args()
    if not 1 <= args.rows <= 1000000 or args.rounds < 1:
        parser.error('expected 1..1000000 rows and at least one round')
    if '/' in args.ghc:
        args.ghc = str(Path(args.ghc).resolve())
    allowed = os.sched_getaffinity(0)
    cpu = max(allowed) if args.cpu is None else args.cpu
    if cpu not in allowed:
        parser.error(f'CPU {cpu} unavailable')
    model = next(line.split(':', 1)[-1].strip() for line in Path('/proc/cpuinfo').read_text().splitlines()
                 if line.startswith('model name'))
    programs, tools = {}, {}
    report = dict(host=platform.platform(), cpu=model, pinned=cpu, rows=args.rows, rounds=args.rounds,
                  tools=tools, timer='perf_counter_ns wall time including process startup and final flush',
                  sources={p.name: sha256(p.read_bytes()).hexdigest() for p in sorted(TEXT.iterdir()) if p.is_file()})
    with TemporaryDirectory(prefix='luna-text-') as folder:
        directory = Path(folder)
        build(directory, 'g++', '-O3', '-std=c++26', '-march=x86-64', '-fno-lto', '-c', TEXT / 'Main.cpp', '-o', 'Main.o')
        if args.before:
            old = args.before.resolve()
            native(directory, programs, tools, 'Before', old / 'luna', old / 'SDK/Luna', [])
            if (old / 'revision').is_file():
                tools['Before']['revision'] = (old / 'revision').read_text().strip()
        native(directory, programs, tools, 'Luna', args.driver.resolve(), args.sdk.resolve(), ['-march=x86-64'])
        references(args, directory, programs, tools)
        os.sched_setaffinity(0, {cpu})
        report['binaries'] = {name: sha256(path.read_bytes()).hexdigest() for name, (path, _) in programs.items()}
        measure(directory, args, programs, report)
    if args.output:
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')


if __name__ == '__main__':
    main()
