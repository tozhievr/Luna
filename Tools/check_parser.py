"""Compare the Earley recognizers on the same physical source snapshots."""
import os
import subprocess
from . import modules
from .config import WORKROOT, build_dir, compile_cached


def build():
    modules.build(target='parse')
    root = build_dir(29) / 'parse'
    root.mkdir(exist_ok=True)
    drivers = WORKROOT / 'Sources/Driver/Parser'
    native = WORKROOT.parent / 'lunacpp/.build/native'
    mapping = native / 'CMakeFiles/luna.dir/driver/light.driver.pipeline.cpp.o.modmap'
    compiler = os.getenv('CLANGXX', '/opt/llvm-native/bin/clang++')
    subprocess.run([
        compiler, '-O2', '-DNDEBUG', '-std=c++26', '-D__CLANG_META',
        '-fconstexpr-steps=10000000', '-Wno-reserved-module-identifier', f'@{mapping}',
        WORKROOT / 'Tests/Reference/Parser.cpp', 'libluna.a', '-ldl', '-fuse-ld=lld', '-o', root / 'reference'
    ], check=True, cwd=native)
    bmi = root.parent / 'Modules' / 'Parser.Units.bmi'
    compile_cached('parse_stream', drivers / 'Stream.cpp', root / 'stream',
                   ['--std=29', f'-fmodule-file=Parser.Units={bmi}'], [bmi])
    return root


def run(path, data):
    p = subprocess.run([path], input=data, capture_output=True, timeout=45)
    if p.returncode:
        raise RuntimeError(f'{path}: exit {p.returncode}, {p.stderr[:250]!r}')
    lines = p.stdout.splitlines()
    return tuple(map(int, lines[0].split())), set(lines[1:])


def check():
    root = build()
    files = sorted((WORKROOT / 'Sources').rglob('*.ixx')) + sorted((WORKROOT / 'Tests').rglob('*.cpp'))
    samples = []
    for line in (WORKROOT / 'Tools/parser/cases.txt').read_bytes().splitlines():
        mode, source = line.split(b'|', 1)
        samples.append((line, mode + b'\n' + source))
    for source in (b'template<class T> struct A { T x; };', b'int f(int n) { return n >> 2; }'):
        samples.extend((source[:i], b'9translation-unit\n' + source[:i]) for i in range(len(source) + 1))
    peak = 0
    regions = 0
    for path in files:
        data = path.read_bytes()
        if len(data) >= 1048576:
            raise ValueError(f'{path} exceeds stream buffer')
        (ok, pos, states, edges, count, errors), _ = run(root / 'stream', b'uunit-item\n' + data)
        if not ok or errors or pos != len(data):
            raise ValueError(f'{path}: failed at byte {pos}, {states} states, {edges} edges')
        peak = max(peak, states)
        regions += count
        # Keep the native whole-file chart inside its default resource limits.
        if len(data) <= 20000:
            samples.append((path, b'9translation-unit\n' + data))
    print(f'{len(files)} files, {regions} regions, peak {peak} states', flush=True)
    accepted = 0
    for label, data in samples:
        expected, original = run(root / 'reference', data)
        actual, parsed = run(root / 'stream', data)
        if actual[:2] != expected or actual[-1]:
            raise ValueError(f'{label}: expected {expected}, received {actual}')
        if original != parsed:
            raise ValueError(f'{label}: differing production {min(original ^ parsed)}')
        if data.startswith(b'9translation-unit\n'):
            streamed, _ = run(root / 'stream', b'uunit-item\n' + data.split(b'\n', 1)[1])
            if streamed[:2] != expected:
                raise ValueError(f'{label}: expected {expected}, streamed {streamed}')
        accepted += actual[0]
    print(f'{len(samples)} matches ({accepted} accepted, {len(samples) - accepted} rejected)')


if __name__ == '__main__':
    check()
