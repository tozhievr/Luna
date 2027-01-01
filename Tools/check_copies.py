"""Validate fixed transfers, overlap, and exact byte bounds at guard pages."""
from argparse import ArgumentParser
import ctypes as c
import mmap
from pathlib import Path
from tempfile import TemporaryDirectory

from .check_cpu import inspect
from .check_floating import ROOT, compile_unit, section

SIZES = (0, 1, 7, 8, 15, 16, 17, 23, 31, 32, 33, 47, 48, 63, 64, 65, 95, 96, 97, 127, 128,
         129, 135, 160, 191, 192, 193, 223, 255, 256, 257, 511)
FLAGS = [
    (['-O0', '-march=x86-64-v4'], 0, ''),
    (['-O1', '-march=x86-64-v4'], 0, ''),
    (['-O2', '-march=x86-64'], 16, 'sse2'),
    (['-O3', '-march=x86-64'], 16, 'sse2'),
    (['-O3', '-march=x86-64', '-mavx'], 32, 'avx'),
    (['-O2', '-march=x86-64-v3'], 32, 'avx2'),
    (['-O3', '-march=x86-64-v3'], 32, 'avx2'),
    (['-O3', '-march=x86-64', '-mavx512f'], 64, 'avx512f avx2'),
    (['-O2', '-march=x86-64-v4'], 64, 'avx512f avx512bw avx2'),
    (['-O3', '-march=x86-64-v4'], 64, 'avx512f avx512bw avx2'),
    (['-O3', '-march=x86-64-v4', '-mprefer-vector-width=128'], 16, 'sse2'),
    (['-O3', '-march=x86-64-v4', '-mprefer-vector-width=256'], 32, 'avx2'),
    (['-O3', '-march=x86-64-v4', '-fno-vectorize'], 0, ''),
]


def unit():
    code = ''
    for n in SIZES:
        for name, op, value in (('copy', 'memcpy', 's'), ('move', 'memmove', 's'),
                                ('fill', 'memset', 'k'), ('zero', 'memset', '0')):
            code += (f'extern "C" void* {name}{n}(char* d,const char* s,int k)'
                     '{return __builtin_' + f'{op}(d,{value},{n});' + '}\n')
        if n:
            code += (f'struct R{n}{{char x[{n}];}};\n'
                     f'extern "C" void* assign{n}(R{n}* d,const R{n}* s,int k)'
                     '{*d=*s;return d;}\n')
    return code


def verify(library, asm, flags, width):
    page = mmap.PAGESIZE
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
    count = 0
    original = bytes((j * 73 + 31) % 256 for j in range(page))
    limit = width * (4 if '-O3' in flags else 2)
    with mmap.mmap(-1, page * 2) as buffer:
        base = c.addressof(c.c_char.from_buffer(buffer))
        assert protect(base + page, page, 0) == 0
        for n in SIZES:
            block = width if 16 <= n <= limit else 0
            while block > n:
                block //= 2
            for op in ('move', 'copy', 'fill', 'zero', 'assign'):
                if not n and op == 'assign':
                    continue
                name = op + str(n)
                code = section(asm, name)
                for size, reg in [(16, '%xmm'), (32, '%ymm'), (64, '%zmm')]:
                    present = any(reg in line and 'movdqu' in line for line in code.splitlines())
                    assert present == (block == size), (flags, name, reg, code)
                assert ('vzeroupper' in code) == (block > 16), (flags, name)
                if block:
                    assert '\trep' not in code and '\tstd' not in code, (flags, name)
                if not library:
                    continue
                fn = getattr(library, name)
                fn.argtypes = [c.c_void_p, c.c_void_p, c.c_int]
                fn.restype = c.c_void_p
                pairs = [(page - n, 3), (1, page - n), (11, 819)]
                if op == 'move':
                    pairs += [(1024, 1024 + delta) for delta in (-65, -31, -1, 0, 1, 17, 32, 63)]
                for dest, src in pairs:
                    buffer[:page] = original
                    expected = bytearray(original)
                    if op in ('fill', 'zero'):
                        expected[dest:dest + n] = bytes([0x86 if op == 'fill' else 0]) * n
                    else:
                        expected[dest:dest + n] = original[src:src + n]
                    address = fn(base + dest, base + src, -122)
                    assert address == base + dest and buffer[:page] == expected, (flags, name, dest, src)
                    count += 1
    return count


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', default=ROOT / 'build/luna', type=Path)
    tool = parser.parse_args().driver.resolve()
    count = 0
    with TemporaryDirectory(prefix='luna-copies-') as folder:
        path = Path(folder)
        available = inspect(path, tool)[2]
        for i, (flags, width, needed) in enumerate(FLAGS):
            asm, lib = compile_unit(path, f'copy{i}', tool, flags, unit(), set(needed.split()) <= available)
            count += verify(lib, asm, flags, width)
        print(f'Fixed transfers passed {count} checks, including guard pages and overlapping ranges')


if __name__ == '__main__':
    main()
