"""Verify counted loops, ordered stores and scalar fallbacks against integer arithmetic."""
from argparse import ArgumentParser
import ctypes as c
import mmap
from pathlib import Path
from random import Random
import re
import subprocess
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute

SOURCE = r"""using Word = unsigned int;
using Count = unsigned long long;
struct View { Word marker; Word* items; Count length; };

extern "C" Word sum(const Word* a, int n, Word acc)
{
    for (int j = 0; j < n; j++) acc += a[j];
    return acc;
}

extern "C" Word scaled(const Word* a, const Word* b, Count n, Word acc)
{
    for (Count j = 0; j < n; ++j) acc = a[j] * b[j] + acc;
    return acc;
}

extern "C" Word selected(const Word* a, Count n, Word seed)
{
    for (Count j = 0; j < n; ++j)
    {
        Word q = a[j];
        seed += (q & 21u) != 0 ? q * q : 0;
    }
    return seed;
}

extern "C" Word guarded(Word* data, Count n, Word seed)
{
    View v{7, data, n};
    Count length = v.length;
    for (Count i = 0; i < length; ++i)
    {
        Word a = v.items[i];
        bool match = a % 8 == 0;
        if (!match) continue;
        Word product = (Count)a * (Count)a;
        Word value = (Count)seed + (Count)product;
        seed = value;
    }
    return seed;
}

extern "C" Word partial(const Word* a, Word* dst, Count n, Word acc)
{
    for (Count j = 0; j < n; ++j)
    {
        acc += a[j];
        dst[j] = acc;
    }
    return acc;
}

extern "C" Word escaped(Word* a)
{
    Word count = 5;
    Word* dest = &count;
    Word acc = 0;
    for (Word j = 0; j < count; ++j)
    {
        acc += a[j];
        dest[j] = acc;
    }
    return count + acc;
}

extern "C" Word skipped(Word* a, Word* b, Count n)
{
    Word acc = 17;
    for (Count j = 0; j < n; ++j)
    {
        Word q = a[j];
        if (!(q & 1)) continue;
        acc += q * b[j];
    }
    return acc;
}

extern "C" Word observe(volatile Word* a, Count n)
{
    Word acc = 0;
    for (Count i = 0; i < n; ++i) acc += a[i];
    return acc;
}

extern "C" Word increment(Word* a, Count n)
{
    Word acc = 0;
    for (Count i = 0; i < n; ++i)
    {
        ++a[i];
        acc += a[i];
    }
    return acc;
}

extern "C" Word early(Word* a, Count n)
{
    Word acc = 1;
    for (Count j = 0; j < n; ++j)
    {
        if (j == 3) return acc;
        acc += a[j];
    }
    return acc;
}
"""

U32 = c.c_uint32
COUNT = c.c_uint64
PTR = c.POINTER(U32)
MASK = (1 << 32) - 1


def pointer(buffer, index=0):
    return c.cast(c.byref(buffer, 4 * index), PTR)


def check_values(lib):
    functions = {
        'sum': [PTR, c.c_int, U32], 'scaled': [PTR, PTR, COUNT, U32],
        'selected': [PTR, COUNT, U32], 'guarded': [PTR, COUNT, U32],
        'partial': [PTR, PTR, COUNT, U32], 'escaped': [PTR],
        'skipped': [PTR, PTR, COUNT], 'observe': [PTR, COUNT],
        'increment': [PTR, COUNT], 'early': [PTR, COUNT]}
    for name, types in functions.items():
        fn = getattr(lib, name)
        fn.argtypes, fn.restype = types, U32
    assert lib.sum(None, -1, 42) == 42 and lib.sum(None, 0, 19) == 19
    assert lib.partial(None, None, 0, 127) == 127
    zeros = (U32 * 1024)()
    assert lib.escaped(zeros) == 0
    assert lib.skipped(zeros, None, len(zeros)) == 17
    rng = Random(7261)
    for n in [*range(69), 95, 1023, 1024, 1025, 16387]:
        for offset in range(4):
            xs = [0, 1, 2, MASK, MASK - 1, 1 << 31]
            xs += [rng.getrandbits(32) for _ in range(n)]
            xs = xs[:n]
            ys = [rng.getrandbits(32) for _ in range(n)]
            seed = rng.getrandbits(32)
            values = (U32 * (n + 8))(*([727] * offset + xs))
            other = (U32 * (n + 8))(*([42] * (3 - offset) + ys))
            a, b = pointer(values, offset), pointer(other, 3 - offset)
            assert lib.sum(a, n, seed) == (seed + sum(xs)) & MASK
            assert lib.scaled(a, b, n, seed) == (seed + sum(x*y for x, y in zip(xs, ys))) & MASK
            assert lib.selected(a, n, seed) == (seed + sum(x*x for x in xs if x & 21)) & MASK
            assert lib.guarded(a, n, seed) == (seed + sum(x*x for x in xs if x % 8 == 0)) & MASK
            assert lib.observe(a, n) == sum(xs) & MASK
            assert lib.early(a, n) == (1 + sum(xs[:3])) & MASK
            # Alias in either direction, including a loop-carried dependency.
            for shift in (-2, 0, 1, 3):
                expected = [101, 102] + xs + [103, 104, 105, 106]
                data = (U32 * len(expected))(*expected)
                total = seed
                for i in range(n):
                    total = (total + expected[2 + i]) & MASK
                    expected[2 + i + shift] = total
                assert lib.partial(pointer(data, 2), pointer(data, 2 + shift), n, seed) == total
                assert list(data) == expected, (n, offset, shift)
            assert lib.increment(a, n) == (sum(xs) + n) & MASK
            assert list(values)[offset:offset + n] == [(x + 1) & MASK for x in xs]


def check_tails(lib):
    page = mmap.PAGESIZE
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
    with mmap.mmap(-1, 4 * page) as data:
        end = c.addressof(c.c_char.from_buffer(data)) + page
        other = end + 2 * page
        for address in (end, other):
            assert protect(address, page, 0) == 0
        for n in range(130):
            a, b = (c.cast(limit - 4 * n, PTR) for limit in (end, other))
            for j in range(n):
                a[j], b[j] = j * 12211, MASK - j
            assert lib.sum(a, n, 9) == (9 + sum(a[:n])) & MASK
            assert lib.scaled(a, b, n, 11) == (11 + sum(a[j] * b[j] for j in range(n))) & MASK
            assert lib.selected(a, n, 5) == (5 + sum(x*x for x in a[:n] if x & 21)) & MASK
            assert lib.guarded(a, n, 0) == sum(x*x for x in a[:n] if x % 8 == 0) & MASK
            assert lib.partial(a, b, n, 13) == (13 + sum(a[:n])) & MASK
            assert b[:n] == [(13 + 12211*j*(j+1)//2) & MASK for j in range(n)]


def check(folder, driver, architecture):
    source = folder / 'loops.cpp'
    source.write_text(SOURCE)
    for level, scalar in [(0, False), (1, False), (2, False), (3, False), (3, True)]:
        path = folder / f'loops{level}-{int(scalar)}'
        obj = path.with_suffix('.o')
        wide = architecture in ('x86-64-v3', 'x86-64-v4')
        options = [f'-march={architecture}'] if architecture != 'sse3' else ['-march=x86-64', '-msse3']
        if scalar:
            options.append('-fno-vectorize')
        execute(folder, driver, '-c', f'-O{level}', *options, source, '-o', obj)
        binary = path.with_suffix('.so')
        subprocess.run(['cc', '-shared', '-nostdlib', '-Wl,-z,noexecstack', obj, '-o', binary], check=True)
        lib = c.CDLL(str(binary))
        check_values(lib)
        check_tails(lib)
        disassembly = subprocess.check_output(['llvm-objdump', '-d', obj], text=True)
        for symbol in ('sum', 'scaled', 'selected', 'guarded', 'partial',
                       'observe', 'skipped', 'increment', 'escaped', 'early'):
            code = disassembly.split(f'<{symbol}>:', 1)[1].split('\n\n', 1)[0]
            eligible = level >= 2 and symbol in ('sum', 'scaled', 'selected', 'guarded', 'partial')
            assert ('(%r8,%rcx,4)' in code) == eligible, (symbol, level)
            packed = eligible and not scalar
            multiplied = packed and symbol not in ('sum', 'partial')
            scan = packed and symbol == 'partial'
            assert ('paddd' in code) == packed, (symbol, level)
            product = 'vpmulld' if wide else 'pmulld' if architecture == 'x86-64-v2' else 'pmuludq'
            assert ('lddqu' in code) == (packed and architecture in ('sse3', 'x86-64-v2'))
            assert ('pmuludq' in code) == (multiplied and product == 'pmuludq')
            assert (product in code) == multiplied, (symbol, level)
            assert ('vzeroupper' in code) == (packed and wide)
            assert ('%zmm' in code) == (packed and architecture == 'x86-64-v4')
            assert ('%k2' in code) == (packed and not scan and architecture == 'x86-64-v4')
            if scan:
                assert ('%k1' in code) == (architecture == 'x86-64-v4')
            assert ('valignd' in code) == (scan and architecture == 'x86-64-v4')
            assert ('pslldq' in code) == (scan and architecture != 'x86-64-v4')
            assert ('vpermd' in code) == (scan and wide)
            assert not re.search(r'\bmfence\b', code)
        print(f'O{level} scalar={scalar} ordered folds, masks, empty inputs and aliasing passed')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--arch', default='x86-64',
                        choices=['x86-64', 'sse3', 'x86-64-v2', 'x86-64-v3', 'x86-64-v4'])
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-loops-') as directory:
        check(Path(directory), args.driver.resolve(), args.arch)
