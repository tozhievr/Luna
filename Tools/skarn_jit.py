"""On-demand compilation of pure scalar regions at function entry."""
import argparse
import ctypes as c
import gc
import json
import mmap
import os
from pathlib import Path
import platform
import resource
import struct
import subprocess
from tempfile import TemporaryDirectory

from .skarn_cli import invoke
from .skarn_canary import Canary
from .skarn_profiles import checked, merge
from .skarn_runtime import bind, load, isolate, wait_for_child

MASK = (1 << 64) - 1
BATCH = 1024
COUNTERS = 2 + 16 * 2


def execute(path, pairs, instrumented):
    with mmap.mmap(-1, 8 * (COUNTERS + len(pairs))) as area:
        shared = memoryview(area).cast('Q')
        try:
            pid = os.fork()
            if not pid:
                try:
                    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
                    module = load(path)
                    fn = module.skarn_lab_kernel
                    fn.argtypes = (c.c_uint64, c.c_uint64)
                    fn.restype = c.c_uint64
                    if instrumented:
                        symbol = '__skarn_counts_skarn_lab_kernel'
                        header = (c.c_uint64 * 2).in_dll(module, symbol)
                        if not 1 <= header[1] <= 16:
                            os._exit(72)
                        counters = (c.c_uint64 * (2 + header[1] * 2)).in_dll(module, symbol)
                    gc.disable()
                    guard = isolate()
                    for i, (x, y) in enumerate(pairs):
                        shared[COUNTERS + i] = fn(x, y)
                    if instrumented:
                        for i in range(len(counters)):
                            shared[i] = counters[i]
                    os._exit(0)
                except BaseException:
                    os._exit(70)
            wait_for_child(pid, 5)
            counts = checked(tuple(shared[:2 + 2 * shared[1]])) if instrumented else None
            if counts and counts[2] != len(pairs):
                raise RuntimeError('incomplete execution counters')
            return list(shared[COUNTERS:]), counts
        finally:
            shared.release()


class Session:
    def __init__(self, source, cpu='generic', validate=False, canary=False):
        if platform.system() != 'Linux' or platform.machine() != 'x86_64':
            raise ValueError('tiered execution requires Linux x86-64')
        self.source = bytes(source)
        self.cpu = cpu
        self.validate = validate
        self.measured = canary
        self.trial = None
        self.trials = 0
        self.instrumented = False
        self.directory = TemporaryDirectory()
        self.tier = -1
        self.remaining = 0
        self.counts = None
        self.transitions = []
        self.reference = {}
        self.interpreting = False
        self.calls = 0

    def __enter__(self):
        return self

    def __exit__(self, *_):
        self.directory.cleanup()

    def compile(self):
        packet = invoke('j', self.source, cpu=self.cpu, profile=self.counts)
        tier, remaining = struct.unpack_from('<BI', packet)
        if tier != self.tier + 1 or tier > 3 or not remaining:
            raise RuntimeError('invalid tier transition')
        root = Path(self.directory.name)
        path = bind(root, tier, packet[5:])
        self.instrumented = tier < 3
        if self.measured and tier == 3:
            baseline = invoke('l', self.source, 2, cpu=self.cpu, profile=self.counts)
            self.path = bind(root, 'base', baseline)
            self.remaining = remaining
            self.trial = Canary(self.path, path)
            self.transitions.append((self.calls, 'canary'))
            return
        self.path = path
        self.tier, self.remaining = tier, remaining
        self.transitions.append((self.calls, tier))

    def interpret(self, pair):
        if pair not in self.reference:
            if len(self.reference) >= BATCH:
                self.reference.clear()
            self.reference[pair] = int(invoke('r', self.source, args=pair))
        return self.reference[pair]

    def run(self, inputs):
        results = []
        while len(results) < len(inputs):
            if not self.remaining and not self.interpreting:
                self.compile()
            count = min(BATCH, len(inputs) - len(results))
            if not self.interpreting:
                count = min(count, self.remaining)
            if self.trial:
                count = min(count, 16 * (512 - len(self.trial.samples)))
            pairs = [(x & MASK, y & MASK) for x, y in inputs[len(results):len(results) + count]]
            if not self.interpreting:
                verdict = 0
                if self.trial:
                    profile = None
                    try:
                        values, verdict, self.trials = self.trial.run(pairs)
                    except (RuntimeError, ValueError, OSError, subprocess.SubprocessError):
                        self.trial = None
                        self.interpreting = True
                        self.transitions.append((self.calls, 'interpreter'))
                        continue
                else:
                    values, profile = execute(self.path, pairs, self.instrumented)
                indices = range(count) if self.validate else (0, count - 1)
                if any(values[i] != self.interpret(pairs[i]) for i in indices):
                    # The region has no effects. Discard all results of the
                    # batch and resume at entry with its saved arguments.
                    self.trial = None
                    self.interpreting = True
                    self.transitions.append((self.calls, 'interpreter'))
                else:
                    if verdict:
                        if verdict == 1:
                            self.tier = 3
                            self.path = self.trial.paths[1]
                        self.trial = None
                        self.transitions.append((self.calls + count, 3 if verdict == 1 else 'rollback'))
                    if profile:
                        self.counts = merge([self.counts, profile]) if self.counts else profile
                        self.remaining -= count
            if self.interpreting:
                values = [self.interpret(pair) for pair in pairs]
            results.extend(values)
            self.calls += count
        return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('--args', type=int, nargs=2, action='append', required=True)
    parser.add_argument('--repeat', type=int, default=1)
    parser.add_argument('--cpu', default='generic')
    parser.add_argument('--validate', action='store_true')
    parser.add_argument('--canary', action='store_true', help='require paired evidence before promoting T3')
    options = parser.parse_args()
    if not 1 <= options.repeat * len(options.args) <= 65536:
        parser.error('expected 1..65536 calls')
    try:
        with options.source.open('rb') as file:
            source = file.read(1048577)
        with Session(source, options.cpu, options.validate, options.canary) as session:
            results = session.run(options.args * options.repeat)
            print(json.dumps(dict(calls=len(results), transitions=session.transitions,
                                  trials=session.trials, last=results[-len(options.args):])))
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
