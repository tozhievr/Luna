"""Check signed and modular array arithmetic, aliasing, tails and ISA restrictions."""
from argparse import ArgumentParser
import ctypes as c
import mmap
from pathlib import Path
from random import Random
from tempfile import TemporaryDirectory

from .check_cpu import inspect
from .check_floating import ROOT, compile_unit, section


TYPES = (
    ('unsigned', 'U32', c.c_uint32), ('unsigned long long', 'U64', c.c_uint64),
    ('int', 'I32', c.c_int32), ('long long', 'I64', c.c_int64),
)
OPERATIONS = {
    'sum': ('d[i]=x[i]+y[i];', lambda d, x, y, z, a, b: x + y),
    'diff': ('d[i]=a-x[i];', lambda d, x, y, z, a, b: a - x),
    'product': ('d[i]=x[i]*y[i];', lambda d, x, y, z, a, b: x * y),
    'linear': ('d[i]=x[i]*a+b;', lambda d, x, y, z, a, b: x * a + b),
    'reverse': ('d[i]=b-a*x[i];', lambda d, x, y, z, a, b: b - a*x),
    'scale': ('d[i]=T(11)*x[i]-T(7);', lambda d, x, y, z, a, b: 11*x - 7),
    'update': ('d[i]+=a*x[i];', lambda d, x, y, z, a, b: d + a*x),
    'delta': ('d[i]-=x[i]*y[i];', lambda d, x, y, z, a, b: d - x*y),
    'three': ('d[i]=x[i]*y[i]+z[i];', lambda d, x, y, z, a, b: x*y + z),
    'locals': ('T p=x[i]*a;d[i]=b+p;', lambda d, x, y, z, a, b: b + x*a),
    'reuse': ('T v=x[i];d[i]=v*v+b;', lambda d, x, y, z, a, b: x*x + b),
    'invert': ('d[i]=a^x[i];', lambda d, x, y, z, a, b: a ^ x),
    'mask': ('d[i]&=y[i];', lambda d, x, y, z, a, b: d & y),
    'merge': ('d[i]=x[i]|a;', lambda d, x, y, z, a, b: x | a),
}
EXCLUDED = """
extern "C" void watch(int* d, const volatile int* x, int n) {
    for(int i=0;i<n;++i)d[i]=x[i]+1;
}
extern "C" void filter(int* d, const int* x, int n) {
    for(int i=0;i<n;++i)if(x[i])d[i]=x[i]+1;
}
extern "C" void step(int* d, const int* x, int n) {
    for(int i=0;i<n;i+=2)d[i]=x[i]*2;
}
extern "C" void overwrite(int *d,const int *x,int n) {
    for(int i=0;i<n;++i){d[i]=x[i]+2;d[i]+=x[i];}
}
extern "C" void escaped(int* x,int n,int b) {
    int* d=&b;
    for(int i=0;i<n;++i)d[i]=x[i]+b;
}
"""


def source():
    unit = EXCLUDED
    for name, suffix, _ in TYPES:
        for key, (body, _) in OPERATIONS.items():
            code = (f'extern "C" void {key}{suffix}(T* d,const T* x,const T* y,const T* z,T a,T b,int n)'
                    + '{for(int i=0;i<n;++i){' + body + '}}\n')
            unit += code.replace('T(', '(T)(').replace('T', name)
    return unit


def cases():
    base = '-march=x86-64'
    v4 = base + '-v4'
    yield [base], 128, 'sse2'
    yield [base, '-msse3'], 128, 'sse3'
    yield [base + '-v2'], 128, 'sse4.2'
    yield [base, '-mavx'], 128, 'avx'
    yield [base + '-v3', '-O2'], 256, 'avx2'
    yield [base, '-mavx512f'], 512, 'avx512f avx2'
    yield [v4], 512, 'avx512f avx512dq avx2'
    yield [v4, '-mno-avx512dq'], 512, 'avx512f avx2'
    yield [v4, '-mprefer-vector-width=128'], 128, 'sse4.2'
    yield [v4, '-mprefer-vector-width=256'], 256, 'avx2'
    yield [v4, '-fno-vectorize'], 0, 'sse2'
    yield [base, '-mno-sse2'], 0, 'sse2'
    yield [v4, '-O1'], 0, 'sse2'
    yield [v4, '-O0'], 0, 'sse2'


def check_code(asm, flags, width, needs):
    for name in ('watch', 'filter', 'step', 'overwrite', 'escaped'):
        assert 'mm' not in section(asm, name), (name, flags)
    for _, suffix, _ in TYPES:
        for key in OPERATIONS:
            name = key + suffix
            body = section(asm, name)
            assert ('%xmm' in body or '%ymm' in body or '%zmm' in body) == bool(width), (flags, name)
            assert ('%ymm' in body) == (width == 256), (flags, name)
            assert ('%zmm' in body) == (width == 512), (flags, name)
            assert ('vzeroupper' in body) == (width > 128), (flags, name)
            assert ('%k1' in body) == (width == 512), (flags, name)
            if key == 'product' and width:
                if suffix.endswith('64'):
                    assert ('vpmullq' in body) == ('avx512dq' in needs)
                    assert ('pmuludq' in body) == ('avx512dq' not in needs)
                else:
                    assert ('pmulld' in body) == (needs not in ('sse2', 'sse3'))


def function(lib, name, scalar):
    fn = getattr(lib, name)
    fn.argtypes = [c.POINTER(scalar)] * 4 + [scalar, scalar, c.c_int]
    fn.restype = None
    return fn


def compare(lib, suffix, scalar):
    rng = Random(4514)
    ptr = c.POINTER(scalar)
    size = c.sizeof(scalar)
    signed = suffix.startswith('I')
    if signed:
        data = [rng.randrange(-15000, 15000) for _ in range(780)]
        a, b = -91, 37
    else:
        data = [rng.getrandbits(size*8) for _ in range(780)]
        a, b = data[:2]
    storage = scalar * len(data)
    count = 0
    for key, (_, operation) in OPERATIONS.items():
        fn = function(lib, key + suffix, scalar)
        for size_n in (0, -1):
            fn(None, None, None, None, a, b, size_n)
        for n in (1, 2, 3, 4, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 97, 129):
            x, y, z = 7, 211, 423
            # Keep signed expressions representable. The unsigned cases
            # also test feedback from earlier writes to each possible input.
            targets = [619, x, y, z, y-2]
            if not signed:
                targets += [x+1, y+7, z+2]
            for d in targets:
                expected = data.copy()
                for j in range(n):
                    result = operation(expected[d+j], expected[x+j], expected[y+j], expected[z+j], a, b)
                    expected[d+j] = scalar(result).value
                buf = storage(*data)
                args = [c.cast(c.byref(buf, offset*size), ptr) for offset in (d, x, y, z)]
                fn(*args, a, b, n)
                if list(buf) != expected:
                    bad = next(i for i in range(len(buf)) if buf[i] != expected[i])
                    raise AssertionError((key, suffix, n, d, bad, buf[bad], expected[bad]))
                count += 1
    return count


def check_boundaries(lib, suffix, scalar):
    page = mmap.PAGESIZE
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
    fn = function(lib, 'three' + suffix, scalar)
    with mmap.mmap(-1, page * 8) as data:
        base = c.addressof(c.c_char.from_buffer(data))
        ends = [base + i * page for i in (1, 3, 5, 7)]
        for address in ends:
            assert protect(address, page, 0) == 0
        for n in range(130):
            args = [c.cast(limit - n * c.sizeof(scalar), c.POINTER(scalar)) for limit in ends]
            out, x, y, z = args
            for i in range(n):
                x[i], y[i], z[i] = i, 13, 7
            fn(out, x, y, z, 0, 0, n)
            assert out[:n] == [i*13 + 7 for i in range(n)]
    return 130


def check(folder, driver):
    available = inspect(folder, driver)[2]
    count = pages = 0
    for index, (flags, width, needed) in enumerate(cases()):
        run = set(needed.split()) <= available
        asm, lib = compile_unit(folder, f'array{index}', driver, flags, source(), run)
        check_code(asm, flags, width, needed)
        print(*flags, f'integers {width} bits, executed={run}', flush=True)
        if lib:
            for _, suffix, scalar in TYPES:
                count += compare(lib, suffix, scalar)
                pages += check_boundaries(lib, suffix, scalar)
    print(f'Integer arrays passed {count} buffer comparisons and {pages} guard page checks')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-integers-') as tmp:
        check(Path(tmp), args.driver.resolve())
