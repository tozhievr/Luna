"""Compare individual paired samples. No discarded measurements after warmup."""
import argparse
import csv
import os
from pathlib import Path
import random
import subprocess
from time import perf_counter_ns

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/bench'
ARRAYS = {'sum', 'dot', 'max', 'serial', 'branch'}


def run(*args, **kwargs):
    result = subprocess.run(args, capture_output=True, timeout=20, **kwargs)
    if result.returncode or result.stderr:
        raise RuntimeError((args, result.returncode, result.stderr.decode()))
    return result.stdout


def measure(path, level, arch=None):
    case = path.stem
    source = b'extern "C" ' + path.read_bytes()
    suffix = f'.{arch}' if arch else ''
    binary = OUT / f'{case}.O{level}{suffix}'
    flag = f'-O{level}'
    commands = {
        'Luna': [ROOT / 'build/luna', flag],
        'Clang': ['clang++', '-std=c++23', flag, '-c', '-x', 'c++', '-', '-o', '-'],
    }
    if arch:
        for command in commands.values():
            command.insert(1, f'-march={arch}')
    times = {name: [] for name in commands}
    objects = {}
    sizes = []
    for i in range(8):
        for name in reversed(commands) if i & 1 else commands:
            start = perf_counter_ns()
            objects[name] = run(*commands[name], input=source)
            elapsed = perf_counter_ns() - start
            if i:
                times[name].append(elapsed)
    inputs = []
    for name, data in objects.items():
        obj = f'{binary}.{name}.o'
        Path(obj).write_bytes(data)
        run('readelf', '-aW', obj)
        sizes.append(next(int(line.split()[1]) for line in run('size', '-A', obj).decode().splitlines()
                          if line.startswith('.text ')))
        run('objcopy', '--redefine-sym', f'kernel={name}', obj)
        inputs.append(obj)
    reference = OUT / f'{case}.gold.o'
    run('clang++', '-O0', '-Dkernel=Reference', '-c', '-x', 'c++', '-', '-o', reference, input=source)
    run('clang++', '-no-pie', '-Wl,-z,noexecstack', OUT / f'runner{int(case in ARRAYS)}.o',
        *inputs, reference, '-o', binary)
    samples = [list(map(int, line.split())) for line in run(binary).splitlines()]
    if len(samples) != 33:
        raise RuntimeError(case)
    yield ['text', 1, *sizes, 1]
    for i, pair in enumerate(zip(*times.values()), 1):
        yield ['compile', i, *pair, 1]
    for i, sample in enumerate(samples, 1):
        yield ['run', i, *sample]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--arch', choices=['x86-64-v3', 'x86-64-v4'], help='Only vectorized reductions')
    arch = parser.parse_args().arch
    allowed = os.sched_getaffinity(0)
    os.sched_setaffinity(0, {4 if 4 in allowed else min(allowed)})
    OUT.mkdir(parents=True, exist_ok=True)
    for array in (0, 1):
        run('clang++', '-O2', *(['-DARRAY'] if array else []), '-c', ROOT / 'Benchmarks/runner.cpp',
            '-o', OUT / f'runner{array}.o')
    jobs = [(path, level) for path in sorted((ROOT / 'Benchmarks/Cases').glob('*.cpp')) for level in range(4)]
    if arch:
        jobs = [(path, level) for path, level in jobs if path.stem in ('sum', 'branch') and level >= 2]
    random.Random(42).shuffle(jobs)
    output = f'{arch}.csv' if arch else 'results.csv'
    with (OUT / output).open('w') as stream:
        writer = csv.writer(stream)
        writer.writerow(['case', 'level', 'metric', 'trial', 'Luna', 'Clang', 'units'])
        for path, level in jobs:
            rows = list(measure(path, level, arch))
            writer.writerows([path.stem, level, *row] for row in rows)
            stream.flush()
            print(path.stem, level, 'verified', flush=True)


if __name__ == '__main__':
    main()
