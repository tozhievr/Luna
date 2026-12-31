"""Deterministic differential testing of the Luna-built driver on Linux x86-64."""
import ctypes as c
from pathlib import Path
import random
import re
import subprocess
from tempfile import TemporaryDirectory
from . import modules
from .config import WORKROOT, compile_source
from .skarn_cli import expression, invoke

MASK = (1 << 64) - 1


def require(condition, detail):
    if not condition:
        raise AssertionError(detail)


def native(directory, name, assembly, types):
    obj = directory / (name + '.o')
    lib = directory / (name + '.so')
    if assembly.startswith(b'\x7fELF'):
        obj.write_bytes(assembly)
    else:
        subprocess.run(['as', '--64', '-o', obj], input=assembly, check=True)
    subprocess.run(['ld', '-shared', '-z', 'noexecstack', '-o', lib, obj], check=True)
    fn = getattr(c.CDLL(str(lib)), name)
    fn.argtypes = types
    fn.restype = c.c_uint64
    return fn


def program(rng, n):
    # Keep the reference independent of both compiler and interpreter.
    ops = ['add', 'sub', 'mul', 'and', 'or', 'xor', 'shl', 'lshr', 'udiv']
    lines = [f'fn @case{n}(%v0:i64,%v1:i64)->i64{{^entry:', '%v2 = iconst.i64 0']
    sequence = []
    for i in range(3, 35):
        op = rng.choice(ops)
        a = i - 1 if i > 12 else rng.randrange(i)
        b = rng.randrange(i)
        rhs = f'%v{b}'
        if op in ('shl', 'lshr'):
            rhs = f'(and {rhs},(iconst.i64 63))'
        if op == 'udiv':
            rhs = f'(or {rhs},(iconst.i64 1))'
        lines.append(f'%v{i} = {op} %v{a},{rhs}')
        sequence.append((op, a, b))
    lines.append('ret %v34}')
    return '\n'.join(lines).encode(), sequence


def reference(sequence, x, y):
    values = [x, y, 0]
    for op, left, right in sequence:
        a, b = values[left], values[right]
        result = dict(add=a+b, sub=a-b, mul=a*b, **{'and': a & b, 'or': a | b},
                      xor=a ^ b, shl=a << (b & 63), lshr=a >> (b & 63), udiv=a // (b | 1))
        values.append(result[op] & MASK)
    return values[-1]


def check_abi(root, asm):
    obj = root / 'sum.o'
    archive = root / 'sum.a'
    binary = root / 'abi'
    subprocess.run(['as', '--64', '-o', obj], input=asm, check=True)
    subprocess.run(['ar', 'rcs', archive, obj], check=True)
    compile_source('--std=29', WORKROOT / 'Sources/Driver/Skarn/Abi.cpp', '-l', archive, '-o', binary)
    subprocess.run([binary], check=True, timeout=5)


def rotate(x, y):
    state = [x, y, 3, 5, 7, 11, 13]
    for _ in range(10):
        state.append(((state[-7] ^ x ^ y) + state[-1]) & MASK)
    return state[-1] ^ x ^ y


SAT_BOUNDARIES = [(0, 0), (MASK, 1), (0, 1), (1 << 63, 1), (1 << 63, MASK),
                  ((1 << 63) - 1, MASK), ((1 << 63) - 1, 1), (MASK, MASK), (1 << 63, 1 << 63)]


def saturate(x, y, op):
    signed = op.startswith('s')
    if signed:
        x, y = c.c_int64(x).value, c.c_int64(y).value
    value = x + y if 'add' in op else x - y
    low = -(1 << 63) if signed else 0
    return min(low + MASK, max(low, value)) & MASK


def branch_cases():
    for name in ('uadd_sat', 'usub_sat', 'sadd_sat', 'ssub_sat'):
        code = f'fn @{name}(%x:i64,%y:i64)->i64{{^entry:ret ({name} %x,%y)}}'
        yield code.encode(), name, lambda x, y, op=name: saturate(x, y, op)

    for name, expected in [
        ('rotate', rotate),
        ('diamond', lambda x, y: ((x ^ y) + 3 * (x + y if x < y else x - y)) & MASK),
        ('carry', lambda x, y: ((x + 4*y) ^ (x ^ y)) & MASK),
        ('countdown', lambda x, y: (x + 4*y) & MASK),
        ('remat', lambda x, y: (((((x ^ 17) * 31 ^ 49) * 79) ^ 2147483647 ^ y) + 2147483648) & MASK),
    ]:
        yield (WORKROOT / 'Tests/skarn' / (name + '.skn')).read_bytes(), name, expected
    for name, expression, expected in [
        ('freeze_div', '(freeze (udiv.exact (iconst.i64 17),(iconst.i64 3)))', lambda x, y: 0),
        ('freeze_nuw', '(freeze (sub.nuw (iconst.i64 1),(iconst.i64 2)))', lambda x, y: 0),
        ('freeze_exact', '(freeze (ashr.exact (iconst.i64 -8),(iconst.i64 2)))', lambda x, y: MASK - 1),
        ('freeze_poison', '(freeze (poison.i64))', lambda x, y: 0),
        ('freeze_overflow', '(freeze (add.nsw (iconst.i64 9223372036854775807),(iconst.i64 1)))', lambda x, y: 0),
        ('freeze_defined', '(freeze (add %x,%y))', lambda x, y: (x + y) & MASK),
        ('freeze_shift', '(freeze (shl %x,(iconst.i64 64)))', lambda x, y: 0),
        ('freeze_nested', '(freeze (xor (freeze (poison.i64)),%y))', lambda x, y: y),
    ]:
        yield f'fn @{name}(%x:i64,%y:i64)->i64{{^b: ret {expression}}}'.encode(), name, expected
    yield b'fn @cancel(%x:i64,%y:i64)->i64{^b:ret (sub (add %x,%y),%y)}', 'cancel', lambda x, y: x
    yield b'fn @cancel2(%x:i64,%y:i64)->i64{^b:ret (sub (mul %x,(iconst.i64 2)),(add %x,%x))}', 'cancel2', lambda x, y: 0
    yield (WORKROOT / 'Tests/skarn/swap.skn').read_bytes(), 'swap', lambda x, y: y
    for literal in (1, 2047, 2048, 4095, 4096, 2147483647, 2147483648):
        name = f'offset_{literal}'
        code = f'fn @{name}(%x:i64,%y:i64)->i64{{^b:%a=add (iconst.i64 {literal}),%x %b=sub %y,(iconst.i64 {literal + 1}) ret (xor %a,%b)}}'
        yield code.encode(), name, lambda x, y, n=literal: ((x+n) ^ (y-n-1)) & MASK
    for op in ('eq', 'ne', 'slt', 'sgt', 'ult', 'ugt'):
        name = 'choose_' + op
        code = f'fn @{name}(%x:i64,%y:i64)->i64{{^entry:br (icmp.{op} %x,%y),^yes,^no ^yes:ret (iconst.i64 1) ^no:ret (iconst.i64 0)}}'

        def expected(x, y, test=op):
            sx, sy = c.c_int64(x).value, c.c_int64(y).value
            predicate = dict(eq=x == y, ne=x != y, slt=sx < sy, sgt=sx > sy, ult=x < y, ugt=x > y)
            return int(predicate[test])

        yield code.encode(), name, expected


def check_classes():
    source = (WORKROOT / 'Tests/skarn/classes.skn').read_bytes()
    normalized = invoke('p', source)
    require(invoke('p', normalized) == normalized, 'memory class round trip')
    for tier in range(4):
        for mode in ('s', 'o'):
            with TemporaryDirectory() as tmp:
                fn = native(Path(tmp), 'classes', invoke(mode, normalized, tier), (c.c_void_p, c.c_void_p))
                for x, y in [(7, 13), (MASK, 1), (0, MASK)]:
                    data = (c.c_uint64 * 2)(x, y)
                    actual = fn(c.addressof(data), c.addressof(data) + 8)
                    reference = int(invoke('r', source, args=(0, 8), memory=(x, y)))
                    require(actual == reference == ((y - x) & MASK) and list(data) == [y, x], (mode, tier))


def check_memory():
    check_classes()
    source = (WORKROOT / 'Tests/skarn/before.skn').read_bytes()
    for tier in range(4):
        for mode in ('s', 'o'):
            with TemporaryDirectory() as tmp:
                fn = native(Path(tmp), 'before', invoke(mode, source, tier), (c.POINTER(c.c_uint64), c.c_uint64))
                for old, new in ((11, 7), (MASK, 2), (0, 0)):
                    memory = (c.c_uint64 * 1)(old)
                    result = fn(memory, new)
                    require(result == (old + new) & MASK and memory[0] == new, ('memory order', tier))
                    require(result == int(invoke('r', source, args=(0, new), memory=(old,))), ('load', tier))


def check():
    from .skarn_profiles import merge
    modules.build(True, target='skarn')
    modules.build(True, target='bridge')
    expr = expression((WORKROOT / 'Tests/bridge/linear.expr').read_bytes(), ['x'])
    require(int(invoke('r', expr, args=(7,))) == 25, 'expression lowering')
    with TemporaryDirectory() as tmp:
        binary = native(Path(tmp), 'expression', invoke('s', expr, 3), (c.c_int64,))
        for x in range(-100, 101):
            require(binary(x) == ((4*x - 3) & MASK), ('expression', x))
    print('201 C++ expression evaluations matched via AST and native code')
    check_memory()
    source = (WORKROOT / 'Tests/skarn/even.skn').read_bytes()
    for scale, rhs in [(6, 14), (2, 9), (0, 0), (0, 5), (MASK, 1), (1 << 63, 1 << 63)]:
        example = source.replace(b'i64 6)', f'i64 {scale})'.encode()).replace(b'i64 14)', f'i64 {rhs})'.encode())
        for expected, line in zip((1, 0), invoke('q', example).splitlines(), strict=True):
            fields = line.split()
            possible = (not rhs or bool(scale and rhs % (scale & -scale) == 0)) if expected else bool(scale or rhs)
            if possible:
                require(fields[1] == b'sat' and int(invoke('r', example, args=[int(fields[2])])) == expected, line)
            else:
                require(fields[1] == b'unsat', line)
    rng = random.Random(20261223)
    source = (WORKROOT / 'Tests/skarn/sum.skn').read_bytes()
    pressure = (WORKROOT / 'Tests/skarn/pressure.skn').read_bytes()
    require(b'spills 0' in invoke('e', pressure, 3), 'scheduled register pressure')
    cases = [(pressure, 'pressure', (c.c_uint64, c.c_uint64), 'pressure'), (source, 'sum', (c.POINTER(c.c_uint64), c.c_int64), None)]
    for code, name, expected in branch_cases():
        cases.append((code, name, (c.c_uint64, c.c_uint64), expected))
    for n in range(24):
        code, ops = program(rng, n)
        cases.append((code, f'case{n}', (c.c_uint64, c.c_uint64), ops))
    count = 0
    for code, name, types, ops in cases:
        canonical = invoke('p', code)
        require(canonical == invoke('p', canonical), name)
        with TemporaryDirectory() as tmp:
            binaries = []
            for tier in range(4):
                directory = Path(tmp) / str(tier)
                directory.mkdir()
                asm = invoke('s', code, tier)
                require(asm == invoke('s', canonical, tier), (name, tier, 'round-trip'))
                binaries.append(native(directory, name, asm, types))
                direct = directory / 'direct'
                direct.mkdir()
                obj = invoke('o', code, tier)
                require(obj == invoke('o', canonical, tier), (name, tier, 'ELF round-trip'))
                binaries.append(native(direct, name, obj, types))
            if not ops or name.endswith('_sat'):
                for folder in (directory, direct):
                    subprocess.run(['objcopy', '-O', 'binary', '-j', '.text', folder / f'{name}.o',
                                    folder / 'code.bin'], check=True)
                require((directory / 'code.bin').read_bytes() == (direct / 'code.bin').read_bytes(),
                        f'{name} T3 differs from GNU as')
            if name.endswith('_sat'):
                random_inputs = random.Random(199)
                for _ in range(10000):
                    x, y = random_inputs.getrandbits(64), random_inputs.getrandbits(64)
                    expected = ops(x, y)
                    require(binaries[-2](x, y) == binaries[-1](x, y) == expected, (name, x, y))
                    count += 2
            if not ops:
                check_abi(Path(tmp), asm)
                loop = asm.split(b'.Lblock1:', 1)[1].split(b'jl .Lblock1', 1)
                require(len(loop) == 2 and b'jmp' not in loop[0], 'expected a direct loop back edge')
                loop = loop[0]
                require(b'[rbp' not in loop and b'push ' not in loop and re.search(rb'add r\w+, \[r\w+\+r\w+\*8\]', loop),
                        'sum loop still spills or misses indexed load')
                trained = Path(tmp) / 'trained'
                trained.mkdir()
                asm = invoke('S', code, 2, (0, 0))
                require(b'jg .Lfalse0' in asm, 'profile did not invert entry branch')
                binaries.append(native(trained, name, asm, types))
                direct = trained / 'direct'
                direct.mkdir()
                binaries.append(native(direct, name, invoke('O', code, 2, (0, 0)), types))
            if callable(ops):
                trained = Path(tmp) / 'trained'
                trained.mkdir()
                # Exercise the opposite layout with the same inputs as the baseline.
                pair = (1, 2) if name in ('choose_eq', 'choose_sgt', 'choose_ugt') else (2, 1)
                if name == 'choose_ne':
                    pair = (0, 0)
                binaries.append(native(trained, name, invoke('S', code, 3, pair), types))
                direct = trained / 'direct'
                direct.mkdir()
                binaries.append(native(direct, name, invoke('O', code, 3, pair), types))
            # Exercise scheduling with a real hot profile on both emitters.
            sample = invoke('k', code, args=(7, 3) if ops else (0, 1), memory=() if ops else (17,))
            profile = merge([tuple(map(int, sample.split()))] * 16)
            for mode in ('s', 'o'):
                folder = Path(tmp) / ('hot-' + mode)
                folder.mkdir()
                binaries.append(native(folder, name, invoke(mode, code, 3, profile=profile), types))
            for i in range(16):
                memory = []
                if ops:
                    x, y = rng.getrandbits(64), rng.getrandbits(64)
                    if callable(ops):
                        if i == 0:
                            x = y
                        if name.endswith('_sat') and i < len(SAT_BOUNDARIES):
                            x, y = SAT_BOUNDARIES[i]
                        expected = ops(x, y)
                    elif ops == 'pressure':
                        expected = ((y-x)**2 + (y-x) + x+y + x-y + x*y + (x^y) + (x&y) + (x|y)) & MASK
                    else:
                        expected = reference(ops, x, y)
                    args = native_args = (x, y)
                else:
                    memory = [rng.randint(-10000, 10000) for _ in range(128)]
                    n = [-5, 0, 1, 2, 127, 128][i] if i < 6 else rng.randrange(128)
                    expected = sum(memory[:max(n, 0)]) & MASK
                    args = (0, n)
                    native_args = ((c.c_uint64 * len(memory))(*memory), n)
                actual = int(invoke('r', canonical, args=args, memory=memory))
                require(actual == expected, (name, args, actual, expected))
                for tier, binary in enumerate(binaries):
                    actual = binary(*native_args)
                    require(actual == expected, (name, tier, args, actual, expected, code))
                    count += 1
    print(f'{len(cases)} round-trips, {count} native executions passed differential checks')


if __name__ == '__main__':
    check()
