"""Check target selection in the native compiler, including OS register state."""
from argparse import ArgumentParser
from pathlib import Path
from shutil import which
import subprocess
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


def inspect(folder, *options):
    result = execute(folder, *options, '--print-target-features')
    line = (result.stderr + result.stdout).decode().split('target=')[-1]
    fields = dict(item.split('=', 1) for item in line.split() if '=' in item)
    features = set(filter(None, fields['features'].split(',')))
    return int(fields['vector']), fields['contract'] != 'off', features


def check(folder, driver, sdk):
    def report(*options):
        return inspect(folder, driver, *options)

    local = report()
    assert local == report('-march=native') == report('-march=auto')
    width, contract, available = local
    assert width == (512 if 'avx512f' in available and 'avx2' in available
                     else 256 if 'avx2' in available else 128)
    assert contract == ('fma' in available)
    for target in ('windows', 'macos'):
        option = f'--target={target}'
        assert report(option) == (128, False, {'sse2'})
        assert report(option, '-march=x86-64-v3') == report('-march=x86-64-v3', option)
        execute(folder, driver, '-march=native', option, '--print-target-features', status=64)

    base = '-march=x86-64'
    v2 = base + '-v2'
    v3 = base + '-v3'
    v4 = base + '-v4'
    assert report(base) == (128, False, {'sse2'})
    assert report(v2) == (128, False, {'sse2', 'sse3', 'ssse3', 'sse4.1', 'sse4.2', 'popcnt'})
    assert report(v3)[:2] == (256, True)
    assert report(v4)[:2] == (512, True)
    for flag in ('-mbogus', '-march=x86-64-v5', '-mprefer-vector-width=64', '-ffp-contract=bogus'):
        execute(folder, driver, flag, '--print-target-features', status=64)
    for level in range(4):
        assert report(v4, f'-O{level}')[:2] == ((512, True) if level >= 2 else (0, False))
    assert report(v4, '-mno-avx')[:2] == (128, False)
    assert report(v4, '-mno-avx2')[:2] == (128, True)
    assert report(v4, '-mno-avx512f')[:2] == (256, True)
    assert report(v4, '-mno-fma')[:2] == (512, False)
    assert report(v4, '-ffp-contract=off')[:2] == (512, False)
    assert report(base, '-mavx2')[:2] == (256, False)
    assert report(base, '-mfma')[:2] == (128, True)
    assert report(base, '-mno-sse2') == (0, False, set())
    assert report(v4, '-fno-vectorize')[:2] == (0, True)
    assert report(v4, '-fno-vectorize', '-fvectorize') == report(v4)
    assert report(v4, '-mno-avx2', '-mavx2')[:2] == (256, True)
    assert report('-mno-fma', v3) == report(v3, '-mno-fma')
    for size in (128, 256, 512):
        assert report(v4, f'-mprefer-vector-width={size}')[0] == size
        assert report(base, f'-mprefer-vector-width={size}')[0] == 128
    assert report(base, '-msse41') == report(base, '-msse4.1')
    assert report(base, '-msse42') == report(base, '-msse4.2')
    assert report(base, '-mavx512') == report(base, '-mavx512f')
    archive = folder / 'Target.ixx'
    archive.write_text('export import pal.config; export constexpr int width = __luna_vector_bits();')
    execute(folder, driver, v4, f'--stdlib-dir={sdk}', '--emit=bmi', archive, '-o', 'Target.bmi')
    for flags, integer, real in (([base], 128, 128), ([base, '-mavx'], 128, 256),
                                 ([v3], 256, 256), ([v4], 512, 512), ([v4, '-O0'], 0, 0),
                                 ([v4, '-fno-vectorize'], 0, 0), ([v4, '-mprefer-vector-width=128'], 128, 128)):
        execute(folder, driver, *flags, '-fmodule-file=Target=Target.bmi', '--check', '-e',
                f'import Target; static_assert(width == {integer});'
                f'static_assert(luna::pal::config::integer_vector_bits == {integer});'
                f'static_assert(luna::pal::config::real_vector_bits == {real});')
    for flags in ([], [base], [base, '-mno-sse2'], [v2], [v3, '-mno-fma'],
                  [base, '-mavx512f'], [v4, '-mprefer-vector-width=128']):
        _, _, features = report(*flags)
        checks = ''.join(f'static_assert(luna::pal::config::has_{name.replace(".", "")}'
                         f' == {str(name in features).lower()});'
                         for name in ('sse2', 'sse3', 'ssse3', 'sse4.1', 'sse4.2', 'avx', 'fma', 'avx2',
                                      'avx512f', 'avx512bw', 'avx512vl', 'avx512dq', 'avx512vnni'))
        execute(folder, driver, *flags, f'--stdlib-dir={sdk}', '--check', '-e', 'import pal.config;' + checks)
    bits = ('extern "C" int count(unsigned long long x){return __builtin_popcountll(x)'
            '+__builtin_ctzll(x)+__builtin_popcount(x)+__builtin_ctz(x);}'
            'int main(){return count(0x80000000000000f0ull)==17?42:1;}')
    for flags, popcnt, tzcnt in (([base], False, False), ([v2], True, False), ([v3], True, True),
                                  ([v3, '-O0'], False, False), ([v3, '-mno-popcnt'], False, True)):
        execute(folder, driver, *flags, '-c', '-e', bits, '-o', 'count.o')
        assembly = subprocess.check_output(['llvm-objdump', '-d', folder / 'count.o'], text=True)
        assert ('popcnt' in assembly) == popcnt and ('tzcnt' in assembly) == tzcnt
        if (not popcnt or 'popcnt' in available) and (not tzcnt or 'bmi' in available):
            execute(folder, driver, *flags, '-e', bits, '-o', 'count')
            execute(folder, folder / 'count', status=42)
    print('Target profiles, feature overrides, optimization levels and PAL passed')


def emulated(folder, driver):
    qemu = which('qemu-x86_64')
    if not qemu:
        raise FileNotFoundError('qemu-x86_64 is required for --qemu')
    for cpu, vector, fma, present, absent in (
            ('qemu64,-pni,-ssse3,-sse4.1,-sse4.2', 128, False, 'sse2', 'sse3'),
            ('core2duo', 128, False, 'ssse3', 'sse4.1'),
            ('Penryn', 128, False, 'sse4.1', 'sse4.2'),
            ('Nehalem', 128, False, 'sse4.2', 'avx'),
            ('SandyBridge', 128, False, 'avx', 'avx2'),
            ('Haswell,-xsave', 128, False, 'sse4.2', 'avx'),
            ('Haswell,-fma', 256, False, 'avx2', 'fma'),
            ('Haswell,-avx2', 128, True, 'fma', 'avx2'),
            ('Haswell', 256, True, 'avx2', 'avx512f')):
        prefix = [qemu, '-cpu', cpu]
        bits, fused, features = inspect(folder, *prefix, driver)
        assert (bits, fused) == (vector, fma), (cpu, features)
        assert present in features and absent not in features, (cpu, features)
        source = ('unsigned dot(unsigned *x,unsigned *y,int n){unsigned s=0;'
                  'for(int i=0;i<n;++i)s+=x[i]*y[i];return s;}'
                  'void scale(double* d,double* a,int n,double k,double b){'
                  'for(int i=0;i<n;++i)d[i]=a[i]*k+b;}'
                  'int main(){unsigned x[97];double a[97],d[97];'
                  'for(int i=0;i<97;++i){x[i]=i;a[i]=0x1.0000002p0;}'
                  'scale(d,a,97,0x1.ffffffcp-1,-1.);'
                  'for(int i=0;i<97;++i)if(d[i]!=' + ('-0x1p-54' if fma else '0.') + ')return 2;'
                  'return dot(x,x,97)==299536?42:1;}')
        execute(folder, *prefix, driver, '-O3', '-e', source, '-o', 'test')
        execute(folder, *prefix, folder / 'test', status=42)
    print('Native detection and generated code passed on 9 emulated x86 profiles')


def main():
    parser = ArgumentParser()
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'SDK/Luna')
    parser.add_argument('--qemu', action='store_true')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-cpu-') as tmp:
        check(Path(tmp), args.driver.resolve(), args.sdk.resolve())
        if args.qemu:
            emulated(Path(tmp), args.driver.resolve())


if __name__ == '__main__':
    main()
