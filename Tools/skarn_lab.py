"""Paired timings for Luna-verified scalar Skarn regions on Linux x86-64."""
import argparse
import ctypes as c
import gc
import json
import mmap
import os
from pathlib import Path
import platform
import random
import resource
from statistics import median
import subprocess
from tempfile import TemporaryDirectory
import time

from .config import compile_source, WORKROOT
from .skarn_cli import invoke
from .skarn_runtime import bind, load, isolate, wait_for_child

MASK = (1 << 64) - 1


def child(libraries, core, pairs, order, rounds, latency, shared):
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    os.sched_setaffinity(0, {core})
    functions = []
    for path in libraries:
        module = load(path)
        batch = module.skarn_lab_batch
        batch.argtypes = (c.c_uint, c.c_uint64, c.c_uint64, c.c_uint)
        batch.restype = c.c_uint64
        functions.append(batch)
    clock = time.perf_counter_ns
    clock()
    gc.disable()
    guard = isolate()
    for x, y, expected in pairs:
        for fn in functions:
            if fn(1, x, y, latency) != expected:
                os._exit(71)
            fn(1024, x, y, latency)
    for i, first in enumerate(order):
        x, y, _ = pairs[i % len(pairs)]
        for idx in (first, 1 - first):
            start = clock()
            result = functions[idx](rounds, x, y, latency)
            elapsed = clock() - start
            shared[2 * i + idx] = elapsed
            if idx == first:
                reference = result
            elif reference != result:
                os._exit(71)
    os._exit(0)


def measure(source, *, core=None, mode='throughput', trials=21, rounds=8192, seed=1,
            args=None, cpu='generic', tiers=(0, 3)):
    if platform.system() != 'Linux' or platform.machine() != 'x86_64':
        raise ValueError('lab requires Linux x86-64')
    if not 3 <= trials <= 101 or not 1 <= rounds <= 262144 or mode not in ('throughput', 'latency'):
        raise ValueError('invalid lab budget or timing mode')
    if len(tiers) != 2 or any(level not in range(4) for level in tiers):
        raise ValueError('expected two tiers from 0 to 3')
    allowed = os.sched_getaffinity(0)
    if core is None:
        core = min(allowed)
    if core not in allowed:
        raise ValueError('CPU not in affinity mask')
    objects = [invoke('l', source, tier, cpu=cpu) for tier in tiers]
    if args is None:
        try:
            lines = invoke('q', source).splitlines()
        except RuntimeError:
            lines = []
        args = [tuple(map(int, line.split()[2:])) for line in lines if b' sat ' in line]
        if not args:
            args = [(7, 13)]
    if not 1 <= len(args) <= 16 or any(len(pair) != 2 for pair in args):
        raise ValueError('expected one to sixteen pairs of i64 values')
    pairs = [(x & MASK, y & MASK, int(invoke('r', source, args=(x & MASK, y & MASK)))) for x, y in args]
    rng = random.Random(seed)
    order = [rng.randrange(2) for _ in range(trials)]
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        harness = root / 'batch.o'
        compile_source('--std=29', '-c', WORKROOT / 'Sources/Driver/Skarn/Lab.cpp', '-o', harness)
        libraries = [bind(root, i, data, harness) for i, data in enumerate(objects)]
        with mmap.mmap(-1, 16 * trials) as area:
            shared = memoryview(area).cast('Q')
            try:
                pid = os.fork()
                if not pid:
                    try:
                        child(libraries, core, pairs, order, rounds, int(mode == 'latency'), shared)
                    except BaseException:
                        os._exit(70)
                wait_for_child(pid, 8)
                timings = [tuple(shared[i:i + 2]) for i in range(0, len(shared), 2)]
            finally:
                shared.release()
    return dict(source='lab', mode=mode, tiers=tiers, core=core, cpu=cpu, seed=seed, paths=len(pairs),
                trials=trials, rounds=rounds, batches_ns=timings,
                median_ns_per_call=[median(column) / rounds for column in zip(*timings)])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--mode', choices=('throughput', 'latency'), default='throughput')
    parser.add_argument('--trials', type=int, default=21)
    parser.add_argument('--rounds', type=int, default=8192)
    parser.add_argument('--seed', type=int, default=1)
    parser.add_argument('--cpu', default='generic')
    parser.add_argument('--core', type=int)
    parser.add_argument('--args', nargs=2, type=int, action='append')
    parser.add_argument('--tiers', type=int, nargs=2, default=(0, 3))
    options = vars(parser.parse_args())
    try:
        with options.pop('source').open('rb') as file:
            source = file.read(1048577)
        print(json.dumps(measure(source, **options)))
    except (OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
