"""Verify floating contraction against separate rounding and the system fma."""
from argparse import ArgumentParser
import ctypes as c
import math
from pathlib import Path
from random import Random
import re
from struct import pack, unpack
import subprocess
from tempfile import TemporaryDirectory

from .check_cpu import inspect
from .check_linux import ROOT, execute


TYPES = [('float', 'f', c.c_float, 13), ('double', 'd', c.c_double, 27)]
BODIES = {
    'add': 'return a*b+c;',
    'radd': 'return c+a*b;',
    'sub': 'return a*b-c;',
    'rsub': 'return c-a*b;',
    'plus': 'c+=a*b;return c;',
    'minus': 'c-=a*b;return c;',
    'split': 'T product=a*b;return product+c;',
    'nested': 'return loadN(a)*loadN(b)+loadN(c);',
    'indexed': 'T array[2]={c,0};int n=0;array[n++]+=a*b;return n==1?array[0]:-999;',
    'once': ('int n=0;T value=takeN(a,&n)*takeN(b,&n)+takeN(c,&n);'
             'return n==3?value:-999;'),
}
SOURCE = '''extern "C" double mixed(float x,float y,double z){return x*y+z;}
'''


def scalar_source():
    source = SOURCE
    for name, suffix, _, _ in TYPES:
        source += (f'{name} load{suffix}({name} x){{return x;}}\n'
                   f'{name} take{suffix}({name} x,int* p){{++*p;return x;}}\n')
        for symbol, body in BODIES.items():
            source += (f'extern "C" {name} {symbol}{suffix}({name} a,{name} b,{name} c){{'
                       + body.replace('T', name).replace('N', suffix) + '}\n')
    return source


def compile_unit(folder, prefix, driver, flags, source, run=True):
    obj = folder / f'{prefix}.o'
    path = folder / f'{prefix}.cpp'
    path.write_text(source)
    execute(folder, driver, *flags, '-c', path, '-o', obj)
    assembly = subprocess.check_output(['llvm-objdump', '-d', obj], text=True)
    assert 'mfence' not in assembly and '<unknown>' not in assembly
    library = None
    if run:
        binary = obj.with_suffix('.so')
        subprocess.run(['cc', '-shared', '-nostdlib', '-Wl,-z,noexecstack,-Bsymbolic', obj, '-o', binary],
                       check=True)
        library = c.CDLL(str(binary))
    return assembly, library


def section(assembly, symbol):
    return assembly.split(f'<{symbol}>:', 1)[1].split('\n\n', 1)[0]


def same(kind, actual, expected):
    return ((math.isnan(actual) and math.isnan(expected))
            or pack(kind, actual) == pack(kind, expected))


def reference(suffix, scalar):
    fma = getattr(c.CDLL('libm.so.6'), 'fmaf' if suffix == 'f' else 'fma')
    fma.argtypes = [scalar] * 3
    fma.restype = scalar
    return fma


def values(suffix, scalar, k):
    # The exact product is 1-2^(-2k). Separate rounding drops the low bit.
    x, y = 1 + 2.**-k, 1 - 2.**-k
    yield from [(x, y, -1.), (x, y, 1.), (-x, y, 1.), (0., -0., 0.), (-0., 0., -0.),
                (-0., -0., -0.), (math.inf, 1., -math.inf), (0., math.inf, 1.),
                (math.nan, 1., 2.), (1., 2., math.nan)]
    rng = Random(42)
    for _ in range(200):
        yield tuple(unpack(suffix, rng.randbytes(c.sizeof(scalar)))[0] for _ in range(3))


def scalar_tests(folder, driver):
    features = inspect(folder, driver)[2]
    available = 'fma' in features
    count = 0
    base = '-march=x86-64'
    cases = [([base], False), ([base, '-mavx2'], False),
             ([base, '-mfma', '-ffp-contract=off'], False),
             ([base + '-v4', '-mno-fma'], False),
             (['-O3', '-ffp-contract=off'], False),
             (['-O3'], available)]
    for level in range(4):
        cases.append(([base, '-mfma', f'-O{level}'], level >= 2))
    for i, (flags, fused) in enumerate(cases):
        assembly, library = compile_unit(folder, f'real{i}', driver, flags, scalar_source(), available or not fused)
        assert not re.search(r'\bvf[nm]', section(assembly, 'mixed'))
        for _, suffix, scalar, k in TYPES:
            fma = reference(suffix, scalar)
            for symbol in BODIES:
                name = symbol + suffix
                contract = fused and symbol != 'split'
                code = section(assembly, name)
                assert bool(re.search(r'\bvf[nm]', code)) == contract, (flags, name, code)
                if not library:
                    continue
                fn = getattr(library, name)
                fn.argtypes = [scalar] * 3
                fn.restype = scalar
                for a, b, z in values(suffix, scalar, k):
                    x = -a if symbol in ('rsub', 'minus') else a
                    y = -z if symbol == 'sub' else z
                    expected = fma(x, b, y) if contract else scalar(scalar(x * b).value + y).value
                    actual = fn(a, b, z)
                    assert same(suffix, actual, expected), (flags, name, a, b, z, actual, expected)
                    count += 1
    print(f'Scalar multiply-add expressions passed {count} comparisons, including side effects')


def register_tests(folder, driver):
    source = ''
    variants = []
    for a in 'abc':
        for b in 'abc':
            for z in 'abc':
                for form in ('{}*{}+{}', '{}*{}-{}', '{}-{}*{}'):
                    expr = form.format(a, b, z)
                    symbol = 'perm' + str(len(variants))
                    source += (f'extern "C" double {symbol}(double a,double b,double c){{return {expr};}}\n')
                    variants.append((symbol, a, b, z, form))
    for op, name in [('+', 'sum'), ('-', 'difference'), ('*', 'product'), ('/', 'quotient')]:
        source += f'extern "C" double {name}(double a,double b){{return b{op}a;}}\n'
    fma = reference('d', c.c_double)
    inputs = [dict(a=1.+2.**-27, b=1.-2.**-27, c=-1.), dict(a=2.5, b=-3.75, c=8.125)]
    for contract in (False, True):
        flags = ['-march=x86-64', '-O3', '-mfma' if contract else '-mno-fma']
        assembly, library = compile_unit(folder, f'leaf{int(contract)}', driver, flags, source,
                                         not contract or 'fma' in inspect(folder, driver)[2])
        for symbol, u, v, w, form in variants:
            code = section(assembly, symbol)
            assert '%rbp' not in code and '%rsp' not in code, (symbol, code)
            assert bool(re.search(r'\bvf[nm]', code)) == contract
            if library:
                fn = getattr(library, symbol)
                fn.argtypes = [c.c_double] * 3
                fn.restype = c.c_double
                for args in inputs:
                    a, b, z = args[u], args[v], args[w]
                    if form == '{}-{}*{}':
                        a, b, z = -b, z, a
                    elif form == '{}*{}-{}':
                        z = -z
                    expected = fma(a, b, z) if contract else a * b + z
                    actual = fn(args['a'], args['b'], args['c'])
                    assert same('d', actual, expected), (symbol, args, actual, expected)
        for name, expected in [('sum', 10.), ('difference', 6.), ('product', 16.), ('quotient', 4.)]:
            assert '%rbp' not in section(assembly, name)
            if library:
                fn = getattr(library, name)
                fn.argtypes = [c.c_double] * 2
                fn.restype = c.c_double
                assert fn(2., 8.) == expected
    print('Scalar leaf operations and 81 register permutations passed')


def fused_inputs(suffix, scalar, k):
    yield from values(suffix, scalar, k)
    bits = 32 if suffix == 'f' else 64
    fraction = 23 if suffix == 'f' else 52
    inf = ((1 << (bits - fraction - 1)) - 1) << fraction
    raw = [0, 1, 2, 3, (1 << fraction) - 1, 1 << fraction, (1 << fraction) + 1, inf - 1, inf]
    special = [unpack(suffix, word.to_bytes(bits // 8, 'little'))[0] for word in raw]
    special += [0.5, 1., 1.5, 2., 1 + 2.**-fraction]
    special += [-x for x in special]
    for a in special:
        for b in special:
            for z in special:
                yield a, b, z
    rng = Random(314159)
    for _ in range(10000):
        a, b, z = (unpack(suffix, rng.randbytes(bits // 8))[0] for _ in range(3))
        yield a, b, z
        if math.isfinite(a * b):
            yield a, b, -scalar(a * b).value


def sdk_fma(folder, driver, sdk):
    source = '''import std.math;
        static_assert(std::fma(2.,3.,4.) == 10.);
        static_assert(std::fma(1.0001220703125f,0.9998779296875f,-1.f) == -0.00000001490116119384765625f);
        static_assert(__builtin_bit_cast(unsigned long long,
            std::fma(0x1.0000002p0,0x1.ffffffcp-1,-1.)) == 0xbc90000000000000ull);
        extern "C" double dfma(double a,double b,double c){return std::fma(a,b,c);}
        extern "C" float ffma(float a,float b,float c){return std::fma(a,b,c);}
    '''
    system = c.CDLL('libm.so.6')
    previous = system.fegetround()
    count = 0
    hardware = 'fma' in inspect(folder, driver)[2]
    for enabled in (False, True):
        flags = ['-march=x86-64', '-mfma' if enabled else '-mno-fma', '-ffp-contract=off',
                 f'--stdlib-dir={sdk}']
        assembly, library = compile_unit(folder, 'fma' + str(int(enabled)), driver, flags, source,
                                         hardware or not enabled)
        assert ('vfmadd' in assembly) == enabled
        assert ('fused_bits' in assembly) != enabled
        if not library:
            continue
        for _, suffix, scalar, k in TYPES:
            target = getattr(library, suffix + 'fma')
            target.argtypes = [scalar] * 3
            target.restype = scalar
            fma = reference(suffix, scalar)
            cases = list(fused_inputs(suffix, scalar, k))
            # x86 glibc FE_TONEAREST, FE_DOWNWARD, FE_UPWARD and FE_TOWARDZERO.
            try:
                for mode in (0, 0x400, 0x800, 0xc00):
                    assert system.fesetround(mode) == 0
                    for a, b, z in cases:
                        actual = target(a, b, z)
                        expected = fma(a, b, z)
                        assert same(suffix, actual, expected), (enabled, mode, suffix, a, b, z, actual, expected)
                        count += 1
            finally:
                assert system.fesetround(previous) == 0
    for value in ('__luna_fma(1.,2.,3.)', '__luna_round(1.,1)'):
        execute(folder, driver, '-march=x86-64', '--check', '-e', f'int main(){{return {value};}}', status=1)
    print(f'SDK std::fma passed {count} comparisons, including cancellation and four rounding modes')


def sdk_rounding(folder, driver, sdk):
    source = '''import std.math;
        static_assert(std::sqrt(0x1p-1074) == 0x1p-537);
        static_assert(std::sqrt(0x1p1000) == 0x1p500);
        static_assert(__builtin_bit_cast(unsigned, std::sqrt(2.f)) == 0x3fb504f3u);
        static_assert(__builtin_bit_cast(unsigned long long, std::sqrt(2.)) == 0x3ff6a09e667f3bcdull);
        static_assert(std::rint(2.5) == 2.0 && std::round(2.5) == 3.0);
        static_assert(std::signbit(std::ceil(-0.25)) && std::isnan(std::sqrt(-1.0)));
        static_assert(std::isinf(__builtin_huge_val()) && !std::isnormal(0.0f));
    '''
    operations = ('sqrt', 'floor', 'ceil', 'trunc', 'round', 'rint', 'nearbyint')
    for name, suffix, _, _ in TYPES:
        for op in operations:
            source += f'extern "C" {name} {suffix}{op}({name} x){{return std::{op}(x);}}\n'
        source += (f'extern "C" int {suffix}class({name} x){{return std::fpclassify(x)'
                   '+(std::signbit(x)?8:0);}\n')
    system = c.CDLL('libm.so.6')
    previous = system.fegetround()
    count = 0
    features = inspect(folder, driver)[2]
    for i, (arch, required) in enumerate((('x86-64', 'sse2'), ('x86-64-v2', 'sse4.1'), ('x86-64-v3', 'avx'))):
        flags = ['-march=' + arch, f'--stdlib-dir={sdk}']
        assembly, library = compile_unit(folder, f'round{i}', driver, flags, source, required in features)
        for op in ('ss', 'sd'):
            assert ('sqrt' + op in assembly)
            assert ('round' + op in assembly) == (i > 0)
            assert ('vround' + op in assembly) == ('vsqrt' + op in assembly) == (i == 2)
        if not library:
            continue
        for _, suffix, scalar, k in TYPES:
            minimum = 2.**(-126 if suffix == 'f' else -1022)
            cases = [0., -0., 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, math.inf, -math.inf, math.nan,
                     minimum, -minimum, 0.5 * minimum, -0.5 * minimum]
            cases += [v for triple in values(suffix, scalar, k) for v in triple]
            classify = getattr(library, suffix + 'class')
            classify.argtypes = [scalar]
            classify.restype = c.c_int
            for x in cases:
                category = (0 if math.isnan(x) else 1 if math.isinf(x) else 2 if x == 0.
                            else 3 if abs(x) < minimum else 4)
                expected = category + (8 if math.copysign(1., x) < 0 else 0)
                assert classify(x) == expected, (arch, suffix, x, expected, classify(x))
            for op in operations:
                target = getattr(library, suffix + op)
                reference_fn = getattr(system, op + ('f' if suffix == 'f' else ''))
                target.argtypes = reference_fn.argtypes = [scalar]
                target.restype = reference_fn.restype = scalar
                try:
                    for mode in (0, 0x400, 0x800, 0xc00):
                        assert system.fesetround(mode) == 0
                        for x in cases:
                            actual = target(x)
                            expected = reference_fn(x)
                            assert same(suffix, actual, expected), (arch, mode, suffix, op, x, actual, expected)
                            count += 1
                finally:
                    assert system.fesetround(previous) == 0
    print(f'Classification, square root and rounding passed {count} arithmetic comparisons')


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'SDK/Luna')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-floating-') as tmp:
        sdk_rounding(Path(tmp), args.driver.resolve(), args.sdk.resolve())
        scalar_tests(Path(tmp), args.driver.resolve())
        register_tests(Path(tmp), args.driver.resolve())
        sdk_fma(Path(tmp), args.driver.resolve(), args.sdk.resolve())


if __name__ == '__main__':
    main()
