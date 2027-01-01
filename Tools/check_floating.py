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


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-floating-') as tmp:
        scalar_tests(Path(tmp), args.driver.resolve())


if __name__ == '__main__':
    main()
