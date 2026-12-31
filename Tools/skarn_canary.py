"""Paired entry-version trials using the next live inputs of a JIT session."""
import ctypes as c
import gc
import mmap
import os
import random
import resource
import time

from .skarn_cli import invoke
from .skarn_runtime import isolate, load, wait_for_child


def worker(paths, pairs, order, shared):
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    os.sched_setaffinity(0, {min(os.sched_getaffinity(0))})
    functions = []
    for path in paths:
        fn = load(path).skarn_lab_kernel
        fn.argtypes = (c.c_uint64, c.c_uint64)
        fn.restype = c.c_uint64
        functions.append(fn)
    clock = time.perf_counter_ns
    clock()
    gc.disable()
    guard = isolate()
    for fn in functions:
        fn(*pairs[0])
    for i, first in enumerate(order):
        chunk = pairs[16*i:16*i+16]
        for j in (first, 1 - first):
            start = clock()
            values = [functions[j](x, y) for x, y in chunk]
            shared[2*i+j] = clock() - start
            if j == first:
                reference = values
            elif reference != values:
                os._exit(71)
        for k, value in enumerate(reference):
            shared[2*len(order)+16*i+k] = value
    os._exit(0)


class Canary:
    def __init__(self, baseline, candidate):
        self.paths = baseline, candidate
        self.samples = []
        self.random = random.Random(1)

    def run(self, pairs):
        count = (len(pairs) + 15) // 16
        if not count or count + len(self.samples) > 512:
            raise ValueError('canary budget exceeded')
        order = [self.random.getrandbits(1) for _ in range(count)]
        with mmap.mmap(-1, 8 * (2*count + len(pairs))) as area:
            shared = memoryview(area).cast('Q')
            try:
                pid = os.fork()
                if not pid:
                    try:
                        worker(self.paths, pairs, order, shared)
                    except BaseException:
                        os._exit(70)
                wait_for_child(pid, 5)
                self.samples.extend(zip(shared[:2*count:2], shared[1:2*count:2]))
                values = list(shared[2*count:])
            finally:
                shared.release()
        record = ' '.join(f'{a} {b}' for a, b in self.samples)
        verdict, trials = map(int, invoke('b', f'{len(self.samples)} {record}'.encode()).split())
        if verdict not in (0, 1, 2) or not 1 <= trials <= len(self.samples):
            raise RuntimeError('invalid promotion decision')
        return values, verdict, trials
