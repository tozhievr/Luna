"""Compare physical and expanded token streams, including decoded literal values."""
import os
import random
import struct
import subprocess
from itertools import zip_longest

from . import modules
from .config import WORKROOT, build_dir, compile_cached


def tokens(data, physical):
    pos = 0
    while pos < len(data):
        token = struct.unpack_from('<IIII', data, pos)
        pos += 16
        if physical:
            yield token
            continue
        kind, = struct.unpack_from('<I', data, pos)
        pos += 4
        length = 8 if kind else 0
        if kind == 4:
            length, = struct.unpack_from('<I', data, pos)
            pos += 4
        if pos + length > len(data):
            raise ValueError('Truncated token value')
        yield (*token, kind, data[pos:pos + length])
        pos += length


def numeric_cases():
    # Use exact strings, including long significands near both range limits.
    rng = random.Random(777)
    for i in range(8):
        values = []
        for _ in range(200):
            if i % 2:
                value = f'0x{rng.getrandbits(64):x}.{rng.getrandbits(80):x}p{rng.randint(-1200, 980):+}'
            else:
                value = f'{rng.getrandbits(60)}.{rng.getrandbits(100)}e{rng.randint(-350, 310):+}'
            values.append(value)
        yield ' '.join(values).encode('ascii')


def check():
    modules.build(target='lex')
    root = build_dir(29) / 'lex'
    root.mkdir(exist_ok=True)
    drivers = WORKROOT / 'Sources/Driver/Lexer'
    native = WORKROOT.parent / 'lunacpp/.build/native'
    mapping = native / 'CMakeFiles/test_skeleton.dir/tests/cppls/test_skeleton.cpp.o.modmap'
    compiler = os.getenv('CLANGXX', '/opt/llvm-native/bin/clang++')
    subprocess.run([
        compiler, '-O2', '-DNDEBUG', '-std=c++26', '-D__CLANG_META',
        '-fconstexpr-steps=10000000', '-Wno-reserved-module-identifier', f'@{mapping}',
        WORKROOT / 'Tests/Reference/Lexer.cpp', 'libluna.a', '-ldl', '-fuse-ld=lld', '-o', root / 'reference'
    ], check=True, cwd=native)
    bmi = root.parent / 'Modules' / 'Lexer.Lexer.bmi'
    compile_cached('stream', drivers / 'Stream.cpp', root / 'stream',
                   ['--std=29', f'-fmodule-file=Lexer.Lexer={bmi}'], [bmi])
    files = sorted((WORKROOT / 'Sources').rglob('*.ixx')) + sorted((WORKROOT / 'Tests').rglob('*.cpp'))
    cases = [bytes(line) for line in (WORKROOT / 'Tools/lexer/cases.txt').read_bytes().splitlines() if line]
    cases.extend(numeric_cases())
    for physical in (True, False):
        count = 0
        inputs = [(path, path.read_bytes()) for path in files]
        if not physical:
            inputs.extend((f'case {i}', case) for i, case in enumerate(cases, 1))
        for path, data in inputs:
            if len(data) > 1048576:
                raise ValueError(f'{path} exceeds stream buffer')
            data = (b'0' if physical else b'1') + data
            expected = subprocess.check_output([root / 'reference'], input=data, timeout=30, stderr=subprocess.PIPE)
            actual = subprocess.check_output([root / 'stream'], input=data, timeout=30, stderr=subprocess.PIPE)
            rows = zip_longest(tokens(expected, physical), tokens(actual, physical))
            for i, (a, b) in enumerate(rows):
                if a != b:
                    raise ValueError(f'{path} token {i}: expected {repr(a)[:160]}, received {repr(b)[:160]}')
                count += 1
        mode = 'physical' if physical else 'expanded with values'
        print(f'Matched {count} tokens ({mode}) in {len(inputs)} inputs')


if __name__ == '__main__':
    check()
