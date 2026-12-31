"""Check direct calls in both directions through the platform ABI."""
import ctypes as c
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from . import modules
from .config import WORKROOT, compile_source
from .check_skarn import MASK, require
from .check_skarn_cross import execute
from .skarn_cli import invoke

CALLER = (WORKROOT / 'Tests/skarn/calls.skn').read_bytes()
COMBINE = b"""fn @combine(%a:i64,%b:i64,%c:i64,%d:i64,%e:i64,%f:i64,%g:i64,%h:i64)->i64{
^entry: ret (add (add (add %a,%b),(add %c,%d)),(add (add %e,%f),(add %g,%h)))
}"""


def shared_pair(root, caller, callee, mode, level):
    objs = []
    for i, code in enumerate((caller, callee)):
        obj = root / f'{i}.o'
        output = invoke(mode, code, level)
        if mode == 's':
            subprocess.run(['as', '--64', '-o', obj], input=output, check=True)
        else:
            obj.write_bytes(output)
        objs.append(obj)
    path = root / f'{mode}.so'
    subprocess.run(['ld', '-shared', '-Bsymbolic', '-o', path, *objs], check=True)
    return c.CDLL(str(path))


def check_typed(samples):
    from .check_win64 import run
    data = (c.c_uint64 * 4)(31, 41, 59, 26)
    address = c.addressof(data)
    for name, function, cases in [
        ('pointer', b'fn @element(%p:ptr,%n:i64)->ptr{^b:ret (gep.inbounds %p,%n,8)}',
         [((address, i), data[i]) for i in range(4)]),
        ('boolean', b'fn @predicate(%x:i1)->i1{^b:ret %x}', [((x, y), min(x, y)) for x, y in samples]),
    ]:
        caller = (WORKROOT / 'Tests/skarn' / (name + '.skn')).read_bytes()
        for source in (caller, function):
            text = invoke('p', source)
            require(invoke('p', text) == text, 'typed round trip')
        for level in (0, 2, 3):
            with TemporaryDirectory() as tmp:
                root = Path(tmp)
                run(root, caller, level, cases, callee_source=function)
                for mode, target in [('a', 'aarch64'), ('v', 'riscv64')]:
                    body = invoke(mode, function, level).replace(b'.L', b'.Lcallee')
                    source = invoke(mode, caller, level) + body
                    if name == 'pointer':
                        results = execute(root, target, source, 'caller', [(list(data), i) for i in range(4)], pointer=True)
                    else:
                        results = execute(root, target, source, 'caller', samples)
                    require(results == tuple(v for _, v in cases), (target, level, name))
                    unwind = subprocess.check_output(['readelf', '-wf', root / 'test.o'])
                    saved = b'r30 (x30)' if target == 'aarch64' else b'r1 (ra)'
                    require(b'DW_CFA_offset: ' + saved + b' at cfa-16' in unwind and
                            b'DW_CFA_restore: ' + saved in unwind, (target, unwind[:700]))
                for mode in ('s', 'o'):
                    fn = shared_pair(root, caller, function, mode, level).caller
                    fn.argtypes = [c.c_uint64, c.c_uint64]
                    fn.restype = c.c_uint64
                    for args, expected in cases:
                        require(fn(*args) == expected, (level, mode, name))
    print('Typed calls, pointer loads, boolean branches and unwind plans passed')


def wide_signature(n):
    params = ','.join(f'%p{i}:i64' for i in range(n))
    args = ['%x', '%y', '%z'] + [f'(iconst.i64 {i * 31})' for i in range(3, n - 2)] + ['%y', '%x']
    caller = f"""fn @caller(%x:i64,%y:i64,%m:mem<0>)->i64{{
        ^entry: %z=xor %x,%y
        %v,%t=call.i64 @wide({','.join(args)}),%m
        ret (add %v,%z),%t
    }}""".encode()
    expr = '%p0'
    for i in range(1, n):
        expr = f'(sub (mul {expr},(iconst.i64 3)),%p{i})'
    callee = f'fn @wide({params})->i64{{^b:ret {expr}}}'.encode()
    return caller, callee


def checksum(args):
    total = args[0]
    for value in args[1:]:
        total = (3 * total - value) & MASK
    return total


def check_luna_pair(root, n, caller, callee):
    # Cross the boundary in both directions, so two identical mistakes
    # in Skarn's caller and callee cannot cancel each other.
    cpp = root / 'signature.cpp'
    params = ','.join(f'Word x{i}' for i in range(n))
    expr = 'x0'
    for i in range(1, n):
        expr = f'({expr} * 3 - x{i})'
    values = [7, 13, 10, *[i * 31 for i in range(3, n - 2)], 13, 7]
    args = ','.join(map(str, values))
    expected = checksum(values)
    cpp.write_text(f'''using Word = unsigned long long;
extern "C" Word caller(Word, Word);
extern "C" Word wide({params});

int main()
{{
    if (wide({args}) != {expected}ull) return 1;
    if (caller(7, 13) != {(expected + 10) & MASK}ull) return 2;
    return 0;
}}
''')
    reference = root / 'reference.cpp'
    reference.write_text(f'using Word = unsigned long long;\nextern "C" Word reference({params}) {{ return {expr}; }}\n')
    objects = [root / 'reference.o']
    compile_source('--std=29', '-c', reference, '-o', objects[0])
    for i, source in enumerate((caller.replace(b'@wide', b'@reference'), callee)):
        obj = root / f'signature{i}.o'
        obj.write_bytes(invoke('o', source, 3))
        objects.append(obj)
    archive = root / 'signature.a'
    subprocess.run(['ar', 'rcs', archive, *objects], check=True)
    exe = root / 'signature'
    compile_source('--std=29', cpp, '-l', archive, '-o', exe)
    subprocess.run([exe], timeout=10, check=True)


def check_wide(samples):
    from .check_win64 import run
    for n in (5, 7, 9, 15, 16):
        caller, callee = wide_signature(n)
        with TemporaryDirectory() as tmp:
            check_luna_pair(Path(tmp), n, caller, callee)
        inputs = [[x, y, x ^ y, *[i * 31 for i in range(3, n - 2)], y, x] for x, y in samples]
        expected = tuple((checksum(args) + args[2]) & MASK for args in inputs)
        for args in inputs:
            require(int(invoke('r', callee, args=args)) == checksum(args), (n, args))
        compact = callee
        for level in (0, 3):
            callee = compact
            if n == 16 and level == 0:
                # Cross the RV64 displacement limit and one Win64 guard page.
                padding = ' '.join(f'%pad{i}=iconst.i64 {i}' for i in range(520))
                callee = compact.replace(b'^b:', b'^b:' + padding.encode() + b' ')
            with TemporaryDirectory() as tmp:
                root = Path(tmp)
                run(root, caller, level, list(zip(samples, expected)), callee_source=callee)
                for mode, target in [('a', 'aarch64'), ('v', 'riscv64')]:
                    body = invoke(mode, callee, level).replace(b'.L', b'.Lwide')
                    source = invoke(mode, caller, level) + body
                    require(execute(root, target, source, 'caller', samples) == expected, (target, level, n))
                for mode in ('s', 'o'):
                    lib = shared_pair(root, caller, callee, mode, level)
                    for fn, values, answers in [(lib.wide, inputs, list(map(checksum, inputs))),
                                                (lib.caller, samples, expected)]:
                        fn.argtypes = [c.c_uint64] * len(values[0])
                        fn.restype = c.c_uint64
                        for args, answer in zip(values, answers):
                            require(fn(*args) == answer, (mode, level, n, args))
    print('5 generated signatures through 16 arguments on SysV, Win64, AAPCS64 and RV64 passed')


def check_limits():
    params = ','.join(f'%x{i}:i64' for i in range(17))
    tokens = ','.join(f'%m{i}:mem<{i}>' for i in range(8))
    inputs = ','.join(f'%m{i}' for i in reversed(range(8)))
    outputs = ','.join(f'%n{i}' for i in range(8))
    args = ','.join('%x' for _ in range(16))
    source = (f'fn @caller(%x:i64,{tokens})->i64{{^b:%v,{outputs}=call.i64 @wide({args}),{inputs} '
              f'ret %v,{outputs}}}')
    code = source.encode()
    printed = invoke('p', code)
    require(invoke('p', printed) == printed, 'eight memory classes')
    with TemporaryDirectory() as tmp:
        lib = shared_pair(Path(tmp), code, wide_signature(16)[1], 'o', 3)
        lib.caller.argtypes = [c.c_uint64]
        lib.caller.restype = c.c_uint64
        for x in [0, 7, 1 << 63, MASK]:
            require(lib.caller(x) == checksum([x] * 16), 'eight classes and sixteen arguments')
    for invalid in [
        f'fn @large({params})->i64{{^b:ret %x0}}',
        source.replace('@wide(', '@wide(%x,'),
        source.replace('%m7,%m6', '%m6,%m6'),
        source.replace('ret %v,%n0', 'ret %v,%m7'),
        source.replace('ret %v,%n0', 'ret %v,%n0,%n0'),
    ]:
        try:
            invoke('p', invalid.encode())
        except RuntimeError as error:
            require(str(error).startswith(('Skarn exit 2:', 'Skarn exit 7:')), str(error))
        else:
            raise AssertionError(invalid)


def check():
    modules.build(True, target='skarn')
    normalized = invoke('p', CALLER)
    require(invoke('p', normalized) == normalized, 'call round trip')
    samples = [(7, 13), (0, 0), (MASK, 5), (1 << 63, MASK), (13, 3)]
    check_limits()
    check_wide(samples)
    check_typed(samples)
    expected = tuple((10*x + 9*y) & MASK for x, y in samples)
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        callee = root / 'combine.o'
        caller = root / 'caller.o'
        archive = root / 'pair.a'
        program = root / 'calls'
        compile_source('--std=29', '-c', WORKROOT / 'Sources/Driver/Skarn/Combine.cpp', '-o', callee)
        for level in range(4):
            code = invoke('s', normalized, level)
            require(code == invoke('s', CALLER, level), 'unstable normalized call')
            for mode in ('s', 'o'):
                if mode == 'o':
                    caller.write_bytes(invoke('o', CALLER, level))
                    info = subprocess.check_output(['readelf', '-r', '-wf', caller])
                    require(info.count(b'R_X86_64_PLT32') == 2 and info.count(b'combine - 4') == 2, info)
                    require(b'DW_CFA_restore: r6' in info, info)
                else:
                    subprocess.run(['as', '--64', '-o', caller], input=code, check=True)
                subprocess.run(['ar', 'rcs', archive, caller, callee], check=True)
                compile_source('--std=29', WORKROOT / 'Sources/Driver/Skarn/Caller.cpp', '-l', archive, '-o', program)
                subprocess.run([program], check=True, timeout=10)
            for mode, target in [('a', 'aarch64'), ('v', 'riscv64')]:
                body = invoke(mode, COMBINE, level).replace(b'.L', b'.Lcallee')
                source = invoke(mode, CALLER, level) + body
                require(execute(root, target, source, 'caller', samples) == expected, (target, level))
    print('4200 Luna to Skarn to Luna calls, 40 QEMU caller/callee checks')


if __name__ == '__main__':
    check()
