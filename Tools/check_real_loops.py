"""Compare floating array loops with ordered scalar operations and inspect the selected ISA."""
from argparse import ArgumentParser
import ctypes as c
import mmap
from pathlib import Path
from random import Random
import re
from tempfile import TemporaryDirectory

from .check_cpu import inspect
from .check_floating import ROOT, TYPES, compile_unit, reference, same, section

MAPS = {
    'linear': 'd[i]=x[i]*a+b;',
    'reverse': 'd[i]=b-a*x[i];',
    'subtract': 'd[i]=a*x[i]-b;',
    'axpy': 'd[i]+=a*x[i];',
    'delta': 'd[i]-=x[i]*y[i];',
    'three': 'd[i]=x[i]*y[i]+z[i];',
    'shift': 'd[i]=b+x[i];',
    'factor': 'd[i]=x[i]*y[i];',
    'divide': 'd[i]=x[i]/a;',
    'scalar': 'd[i]=x[i]*T(2)-T(1);',
    'split': 'T p=x[i]*a;d[i]=p+b;',
    'reuse': 'T v=x[i];d[i]=v*v+b;',
}

FALLBACK = '''
extern "C" void watch(double* d,const volatile double* x,int n){
    for(int i=0;i<n;i++)d[i]=x[i]*2.+3.;
}
extern "C" void guarded(float* d,const float* x,int n){
    for(int i=0;i<n;i++){if(x[i]>0.f)d[i]=x[i]+1.f;}
}
extern "C" void again(float* d,const float* x,int n){
    for(int i=0;i<n;i++){d[i]=x[i]+1.f;d[i]*=2.f;}
}
extern "C" void different(float* d,const double* x,int n){
    for(int i=0;i<n;i++)d[i]=x[i]*2.+1.;
}
extern "C" void touched(float* d,const float* x,int n){
    for(int i=0;i<n;i++){d[i]=x[i]+1.f;++i;}
}
'''


def map_source():
    source = FALLBACK
    for name, suffix, _, _ in TYPES:
        for key, body in MAPS.items():
            source += (f'extern "C" void {key}{suffix}(T* d,const T* x,const T* y,const T* z,T a,T b,int n)'
                       + '{for(int i=0;i<n;++i){' + body + '}}\n').replace('T', name)
    return source


def cases():
    base = '-march=x86-64'
    v4 = base + '-v4'
    yield [base], 128, False, 'sse2'
    yield [base, '-msse3'], 128, False, 'sse3'
    yield [base + '-v2'], 128, False, 'sse4.2'
    yield [base, '-mavx'], 256, False, 'avx'
    yield [base, '-mfma'], 256, True, 'fma'
    yield [base + '-v3', '-O2'], 256, True, 'avx2 fma'
    yield [v4], 512, True, 'avx512f avx2 fma'
    yield [v4, '-mno-fma'], 512, False, 'avx512f avx2'
    yield [v4, '-mprefer-vector-width=128'], 128, True, 'fma'
    yield [v4, '-mprefer-vector-width=256'], 256, True, 'avx2 fma'
    yield [v4, '-ffp-contract=off'], 512, False, 'avx512f avx2'
    yield [v4, '-fno-vectorize'], 0, True, 'fma'
    yield [base, '-fno-vectorize'], 0, False, 'sse2'
    yield [v4, '-O1'], 0, False, 'sse2'
    yield [v4, '-O0'], 0, False, 'sse2'


def evaluate(name, x, y, z, d, a, b, cast, fma):
    if name == 'linear':
        return fma(x, a, b)
    if name == 'reverse':
        return fma(-a, x, b)
    if name == 'subtract':
        return fma(a, x, -b)
    if name == 'axpy':
        return fma(a, x, d)
    if name == 'delta':
        return fma(-x, y, d)
    if name == 'three':
        return fma(x, y, z)
    if name == 'shift':
        return cast(b + x)
    if name == 'factor':
        return cast(x * y)
    if name == 'divide':
        return cast(x / a)
    if name == 'scalar':
        return fma(x, 2., -1.)
    if name == 'split':
        return cast(cast(x * a) + b)
    if name == 'reuse':
        return fma(x, x, b)
    raise AssertionError(name)


def map_tests(folder, driver):
    count = 0
    available = inspect(folder, driver)[2]
    for index, (flags, width, fused, needed) in enumerate(cases()):
        execute = set(needed.split()).issubset(available)
        assembly, library = compile_unit(folder, f'map{index}', driver, flags, map_source(), execute)
        for symbol in ('watch', 'guarded', 'again', 'different', 'touched'):
            assert not re.search(r'\b\w+p[ds]\b|vzeroupper', section(assembly, symbol)), (flags, symbol)
        for _, suffix, scalar, k in TYPES:
            rng = Random(15)
            pointer = c.POINTER(scalar)

            def cast(x):
                return scalar(x).value

            def unfused(x, y, z):
                return cast(cast(x * y) + z)

            operation = reference(suffix, scalar) if fused else unfused
            a, b = 1. - 2.**-k, -1.
            data = [cast(rng.uniform(-1.5, 1.5)) for _ in range(1400)]
            data[::7] = [1. + 2.**-k] * len(data[::7])
            for symbol in MAPS:
                name = symbol + suffix
                code = section(assembly, name)
                packed = bool(re.search(r'\b(?:v?(?:add|sub|div|mul)|vf\w+)p[ds]\b', code))
                assert packed == bool(width), (flags, name, code)
                assert ('%ymm' in code) == (width == 256), (flags, name)
                assert ('%zmm' in code) == (width == 512), (flags, name)
                assert ('vzeroupper' in code) == (width > 128), (flags, name)
                combine = symbol in ('linear', 'reverse', 'subtract', 'axpy', 'delta', 'three', 'scalar', 'reuse')
                assert bool(re.search(r'\bvf[nm]', code)) == (fused and combine), (flags, name)
                if not library:
                    continue
                fn = getattr(library, name)
                fn.argtypes = [pointer] * 4 + [scalar, scalar, c.c_int]
                fn.restype = None
                for n in (-1, 0):
                    fn(None, None, None, None, a, b, n)
                for n in (1, 3, 7, 8, 15, 16, 31, 32, 33, 63, 64, 65, 97, 257):
                    for source in (1, 299, 300, 301, 313, 601, 939):
                        array = (scalar * len(data))(*data)
                        expected = data.copy()
                        target = 300
                        second = 600
                        third = 938
                        if source == 601 or source == 939:
                            target = source
                            source = 1
                        for i in range(n):
                            expected[target + i] = evaluate(
                                symbol, expected[source + i], expected[second + i], expected[third + i],
                                expected[target + i], a, b, cast, operation)
                        ptrs = [c.cast(c.byref(array, j * c.sizeof(scalar)), pointer)
                                for j in (target, source, second, third)]
                        fn(*ptrs, a, b, n)
                        if bytes(array) != bytes((scalar * len(expected))(*expected)):
                            for j, value in enumerate(expected):
                                assert same(suffix, array[j], value), (flags, name, n, target, source,
                                                                       j, array[j], value)
                        count += 1
        print(f'{" ".join(flags)} maps {width} bits, fma={fused}, executed={execute}')
    print(f'Array arithmetic passed {count} buffer comparisons, including partial overlap')


REDUCTIONS = {
    'sum': 's+=x[i];',
    'dot': 's+=x[i]*y[i];',
    'minus': 's-=x[i]*k;',
    'copy': 'T p=x[i]*y[i];s=s+p;',
}


def sum_source():
    source = ''
    for name, suffix, _, _ in TYPES:
        for key, body in REDUCTIONS.items():
            source += (f'extern "C" T {key}{suffix}(const T* x,const T* y,T s,T k,long n)'
                       + '{for(long i=0;i<n;++i){' + body + '}return s;}\n').replace('T', name)
    return source


def sum_tests(folder, driver):
    available = inspect(folder, driver)[2]
    count = 0
    for index, (flags, vector, fused, needed) in enumerate(cases()):
        for reorder in (False, True):
            extra = ['-fassociative-math'] if reorder else []
            if index == 6 and reorder:
                extra = ['-ffast-math']
            if index == 6 and not reorder:
                extra = ['-ffast-math', '-fno-associative-math', '-ffp-contract=on']
            width = vector if reorder else 0
            run = set(needed.split()).issubset(available)
            assembly, library = compile_unit(folder, f'sum{index}-{int(reorder)}', driver, flags + extra,
                                             sum_source(), run)
            for _, suffix, scalar, k in TYPES:
                rng = Random(4564)
                fma = reference(suffix, scalar)
                pointer = c.POINTER(scalar)

                def cast(x):
                    return scalar(x).value

                x = (scalar * 520)(*[rng.uniform(-2., 2.) for _ in range(520)])
                y = (scalar * 520)(*[rng.uniform(-2., 2.) for _ in range(520)])
                x[0], y[0] = 1 + 2.**-k, 1 - 2.**-k
                scale = -(1 - 2.**-k)
                for key in REDUCTIONS:
                    name = key + suffix
                    code = section(assembly, name)
                    packed = bool(re.search(r'\b(?:v?(?:add|sub|mul)|vf\w+)p[ds]\b', code))
                    assert packed == bool(width), (flags, extra, name, code)
                    assert ('%zmm' in code) == (width == 512)
                    if key == 'sum' and width > 128:
                        assert re.search(r'\bvaddp[sd]\s+[^,\n]*\(%r9,', code), (flags, name, code)
                    if key == 'sum' and width:
                        fourth = re.search(r'\b(?:v?addp[sd])\b[^\n]*,\s*%[xyz]mm5', code)
                        assert bool(fourth) == ('-O2' not in flags), (flags, name, code)
                    assert ('vzeroupper' in code) == (width > 128)
                    contract = fused and key != 'sum' and (key != 'copy' or '-ffast-math' in extra
                                                           and '-ffp-contract=on' not in extra)
                    assert bool(re.search(r'\bvf[nm]', code)) == contract, (flags, extra, name)
                    if not library:
                        continue
                    fn = getattr(library, name)
                    fn.argtypes = [pointer, pointer, scalar, scalar, c.c_long]
                    fn.restype = scalar
                    assert fn(None, None, -1., scale, -3) == -1.
                    assert fn(None, None, -1., scale, 0) == -1.
                    for n in (1, 2, 3, 4, 5, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 129, 513):
                        expected = -1.
                        for i in range(n):
                            factor = -scale if key == 'minus' else y[i]
                            if key == 'sum':
                                expected = cast(expected + x[i])
                            elif contract:
                                expected = fma(x[i], factor, expected)
                            else:
                                expected = cast(expected + cast(x[i] * factor))
                        actual = fn(x, y, -1., scale, n)
                        if not width:
                            assert same(suffix, actual, expected), (flags, extra, key, suffix, n, actual, expected)
                        else:
                            assert abs(actual - expected) <= (0.0001 if suffix == 'f' else 1e-12), (
                                flags, extra, key, suffix, n, actual, expected)
                        count += 1
    print(f'Ordered and reassociated sums passed {count} comparisons')


def page_tests(folder, driver):
    # Place each slice immediately before a separate inaccessible page.
    # Reading and then discarding an inactive element would still fault.
    available = inspect(folder, driver)[2]
    count = 0
    for i, options in enumerate((['-mfma'], ['-mno-fma'])):
        flags = ['-march=x86-64', '-mavx512f', '-fassociative-math', *options]
        execute = {'avx512f', 'avx2'} <= available and (i == 1 or 'fma' in available)
        code, library = compile_unit(folder, f'pages{i}', driver, flags, map_source() + sum_source(), execute)
        for _, suffix, scalar, _ in TYPES:
            for name in ('three', 'factor', 'dot', 'sum'):
                body = section(code, name + suffix)
                assert 'kmovw' in body and '%k1' in body, (flags, name, body)
            if not library:
                continue
            ptr = c.POINTER(scalar)
            page = mmap.PAGESIZE
            protect = c.CDLL(None).mprotect
            protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
            with mmap.mmap(-1, page * 8) as memory:
                base = c.addressof(c.c_char.from_buffer(memory))
                ends = [base + offset * page for offset in (1, 3, 5, 7)]
                for address in ends:
                    assert protect(address, page, 0) == 0
                three = getattr(library, 'three' + suffix)
                three.argtypes = [ptr] * 4 + [scalar, scalar, c.c_int]
                three.restype = None
                dot = getattr(library, 'dot' + suffix)
                dot.argtypes = [ptr, ptr, scalar, scalar, c.c_long]
                dot.restype = scalar
                for n in range(130):
                    out, x, y, z = [c.cast(e - c.sizeof(scalar) * n, ptr) for e in ends]
                    for j in range(n):
                        x[j], y[j], z[j] = j, 2, 1
                    three(out, x, y, z, 0, 0, n)
                    assert out[:n] == [j * 2 + 1 for j in range(n)]
                    assert dot(x, y, 5, 0, n) == n * (n - 1) + 5
                    count += 2
    print(f'Guard pages passed {count} masked loads and stores')


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-maps-') as tmp:
        page_tests(Path(tmp), args.driver.resolve())
        sum_tests(Path(tmp), args.driver.resolve())
        map_tests(Path(tmp), args.driver.resolve())


if __name__ == '__main__':
    main()
