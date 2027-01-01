"""Paired Linux x86-64 microbenchmark for the repository's sum fixture only."""
import argparse
import ctypes as c
import os
from pathlib import Path
from random import Random
from statistics import median
from tempfile import TemporaryDirectory
from time import perf_counter_ns

from . import modules
from .check_skarn import native, require
from .config import WORKROOT
from .skarn_cli import invoke


def bench():
    cli = argparse.ArgumentParser()
    cli.add_argument('--cpu', default='generic')
    cli.add_argument('--vector', choices=(3, 4), type=int, help='compare x86-64-v2 and v3/v4 at O3')
    options = cli.parse_args()
    if options.vector:
        from .check_x86 import features
        required = {'avx2'} if options.vector == 3 else {'avx2', 'avx512f'}
        if not required.issubset(features()):
            cli.error('host lacks requested SIMD features')
    labels = ('v2', f'v{options.vector}') if options.vector else ('O1', 'O2')
    modules.build(target='skarn')
    source = (WORKROOT / 'Tests/Skarn/sum.skn').read_bytes()
    with TemporaryDirectory() as tmp:
        functions = {}
        for level in (1, 2):
            directory = Path(tmp) / str(level)
            directory.mkdir()
            isa = options.vector if options.vector and level == 2 else 2
            assembly = invoke('s', source, 3 if options.vector else level, cpu=options.cpu, isa=isa)
            if options.vector and level == 2:
                if b'vpaddq' not in assembly:
                    cli.error('cost model selected only the scalar path')
                print('SIMD width:', 512 if b'zmm0' in assembly else 256)
            functions[level] = native(directory, 'sum', assembly, (c.POINTER(c.c_uint64), c.c_int64))
        affinity = os.sched_getaffinity(0)
        try:
            os.sched_setaffinity(0, {min(affinity)})
            rng = Random(20261223)
            for size in (4096, 262144):
                values = [rng.randrange(1024) for _ in range(size)]
                expected = sum(values)
                data = (c.c_uint64 * size)(*values)
                repeats = 1048576 // size
                samples = {1: [], 2: []}
                for pair in range(25):
                    levels = [1, 2]
                    rng.shuffle(levels)
                    for level in levels:
                        fn = functions[level]
                        start = perf_counter_ns()
                        total = 0
                        for _ in range(repeats):
                            total += fn(data, size)
                        duration = perf_counter_ns() - start
                        require(total == expected * repeats, (level, size, total))
                        if pair >= 4:
                            samples[level].append(duration / (repeats * size))
                ratios = [a / b for a, b in zip(samples[1], samples[2])]
                print(f'n={size}, median ns/element: {labels[0]}={median(samples[1]):.3f}, '
                      f'{labels[1]}={median(samples[2]):.3f}, median paired speedup={median(ratios):.2f}x')
        finally:
            os.sched_setaffinity(0, affinity)


if __name__ == '__main__':
    bench()
