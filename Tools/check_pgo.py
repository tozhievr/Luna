"""Check native counters against the interpreter, import, merge and replay."""
import ctypes as c
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory

from . import modules, skarn_profiles as profiles
from .check_skarn import require
from .config import WORKROOT
from .skarn_cli import invoke, assemble
from .link_cli import link, run


def cli(*args, reject=False):
    result = subprocess.run([sys.executable, '-m', 'Tools.skarn_cli', *args],
                            capture_output=True, timeout=15)
    require(bool(result.returncode) == reject, (args, result.stderr[:300]))
    return result.stdout


async def standalone(root):
    entry, body, app = (root / name for name in ('start.o', 'paths.o', 'counter-app'))
    source = (WORKROOT / 'Tests/skarn/paths.skn').read_bytes()
    start = (WORKROOT / 'Tests/link/counters.s').read_bytes()
    entry.write_bytes(assemble('x86_64', start))
    body.write_bytes(invoke('g', source, 3))
    expected = profiles.merge(tuple(map(int, invoke('k', source, args=args).split())) for args in [(17, 0), (1, 2)])
    for attempt in range(2):
        if attempt:
            entry.write_bytes(assemble('x86_64', start.replace(b'mov edi, 17', b'mov edi, 17\n.space 256, 0x90')))
        stats = await link([entry, body], app)
        require(stats['scanned'] == 2 - attempt, stats)
        segments = subprocess.check_output(['readelf', '-lW', app])
        loads = [line for line in segments.splitlines() if line.lstrip().startswith(b'LOAD')]
        require(len(loads) == 2 and b'R E' in loads[0] and b'RW ' in loads[1] and b'RWE' not in segments, loads)
        actual = profiles.decode(subprocess.check_output([app], timeout=5))
        require(actual == expected, (actual, expected))
    print('Native Skarn ELF counters passed with the incremental Luna linker')


def check(root):
    fixture = WORKROOT / 'Tests/skarn/sum.skn'
    source = fixture.read_bytes()
    key = root / 'key'
    key.write_bytes(os.urandom(32))
    raw = root / 'counts'
    frozen = root / 'native.pgo'
    sample = root / 'interp.pgo'
    cli('profile', fixture, '--profile-out', sample, '--profile-key', key, '--args', '0', '0')
    training = profiles.load(sample, key.read_bytes(), invoke('p', source))
    reference = []
    for n in [0, 1, 2, 7, 11, 37]:
        words = invoke('k', source, args=(0, n), memory=range(n))
        reference.append(tuple(map(int, words.split())))
    expected = profiles.merge(reference * 16)
    for level in range(4):
        obj = root / f'sum{level}.o'
        lib = obj.with_suffix('.so')
        flags = ['--profile-use', sample, '--profile-key', key] if level >= 2 else []
        cli('opt', fixture, '--instrument', '-c', '-O', str(level), '-o', obj, *flags)
        subprocess.run(['ld', '-shared', '-z', 'noexecstack', '-o', lib, obj], check=True)
        module = c.CDLL(str(lib))
        fn = module.sum
        fn.argtypes = (c.POINTER(c.c_uint64), c.c_uint64)
        fn.restype = c.c_uint64
        array = (c.c_uint64 * 37)(*range(37))

        def run(n):
            return fn(array, n) == n * (n - 1) // 2

        with ThreadPoolExecutor(max_workers=4) as workers:
            require(all(workers.map(run, [0, 1, 2, 7, 11, 37] * 16)), level)
        counts = (c.c_uint64 * 8).in_dll(module, '__skarn_counts_sum')
        require(tuple(counts) == expected, (level, tuple(counts), expected))
        raw.write_bytes(bytes(counts))
    cli('profile', fixture, '--counters', raw, '--profile-key', key, '--profile-out', frozen)
    options = ['--profile-key', key, '--profile-use', frozen, '--profile-use', sample]
    merged = profiles.merge([expected, training])
    report = cli('explain', fixture, '-O3', *options)
    require(b'profile matched' in report and report == invoke('e', source, 3, profile=merged), report)
    obj = root / 'release.o'
    cli('opt', fixture, '-O3', '-c', '-o', obj, *options)
    require(obj.read_bytes() == invoke('o', source, 3, profile=merged), 'release replay')
    require(b'__skarn_counts_' not in obj.read_bytes(), 'instrumentation leaked')
    cli('explain', WORKROOT / 'Tests/skarn/swap.skn', '-O3', *options, reject=True)
    for index in (0, 1, 2, 3, 6, 7):
        altered = list(expected)
        altered[index] += 1
        raw.write_bytes(bytes((c.c_uint64 * 8)(*altered)))
        cli('profile', fixture, '--counters', raw, '--profile-key', key, '--profile-out', sample, reject=True)
    damaged = bytearray(frozen.read_bytes())
    damaged[-1] ^= 1
    frozen.write_bytes(damaged)
    cli('explain', fixture, '-O3', *options, reject=True)
    try:
        profiles.merge([(1, 1, 0xffffffff, 0), (1, 1, 1, 0)])
    except ValueError:
        pass
    else:
        raise AssertionError('counter overflow accepted')
    print('384 concurrent native calls, authenticated PGO merge, replay and rejection checks passed')


if __name__ == '__main__':
    modules.build(target='skarn')
    modules.build(target='link')
    with TemporaryDirectory() as tmp:
        check(Path(tmp))
        run(standalone(Path(tmp)))
