"""Execute the .text of trusted, relocation-free Win64 COFF fixtures on Linux."""
import ctypes as c
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from . import modules
from .check_skarn import MASK, native, require, rotate, branch_cases, SAT_BOUNDARIES
from .check_x86 import features
from .config import WORKROOT
from .skarn_cli import invoke, assemble

# The host passes one array of sixteen words. The thunk builds a Win64 call
# frame including home space, checks preserved registers, and returns on SysV.
THUNK = b"""
.intel_syntax noprefix
.text
.globl run_fixture
run_fixture:
  sub rsp, 136
  mov r10, rdi
  mov rcx, [r10]
  mov rdx, [r10+8]
  mov r8, [r10+16]
  mov r9, [r10+24]
  mov rax, [r10+32]
  mov [rsp+32], rax
  mov rax, [r10+40]
  mov [rsp+40], rax
  mov rax, [r10+48]
  mov [rsp+48], rax
  mov rax, [r10+56]
  mov [rsp+56], rax
  mov rax, [r10+64]
  mov [rsp+64], rax
  mov rax, [r10+72]
  mov [rsp+72], rax
  mov rax, [r10+80]
  mov [rsp+80], rax
  mov rax, [r10+88]
  mov [rsp+88], rax
  mov rax, [r10+96]
  mov [rsp+96], rax
  mov rax, [r10+104]
  mov [rsp+104], rax
  mov rax, [r10+112]
  mov [rsp+112], rax
  mov rax, [r10+120]
  mov [rsp+120], rax
  mov rdi, 13247
  mov rsi, 73824
  call .Lwin64
  cmp rdi, 13247
  jne .Lfailed
  cmp rsi, 73824
  jne .Lfailed
  add rsp, 136
  ret
.Lfailed:
  ud2
.p2align 4
.Lwin64:
"""


def run(root, code, level, cases, isa=2, callee_source=None):
    asm = invoke('w', code, level, isa=isa)
    obj = root / 'fixture.obj'
    blob = root / 'fixture.bin'
    obj.write_bytes(assemble('x86_64-windows', asm))
    if b'.seh_proc' in asm:
        unwind = subprocess.check_output(['llvm-readobj', '--unwind', obj])
        require(b'PUSH_NONVOL reg=RDI' in unwind and b'PUSH_NONVOL reg=RSI' in unwind, unwind[:900])
    if callee_source or b'call combine' in asm:
        from .check_calls import COMBINE
        callee = root / 'callee.obj'
        callee.write_bytes(assemble('x86_64-windows', invoke('w', callee_source or COMBINE, level)))
        pe = root / 'caller.exe'
        subprocess.run(['lld-link', '/entry:caller', '/subsystem:console', '/nodefaultlib',
                        '/out:' + str(pe), obj, callee], check=True)
        obj = pe
    subprocess.run(['objcopy', '-O', 'binary', '-j', '.text', obj, blob], check=True)
    payload = THUNK + f'  .incbin "{blob}"\n.section .note.GNU-stack,"",@progbits\n'.encode()
    fn = native(root, 'run_fixture', payload, (c.POINTER(c.c_uint64),))
    for args, expected in cases:
        actual = fn((c.c_uint64 * 16)(*args))
        require(actual == expected & MASK, (code[:30], level, isa, args, actual, expected))
    return len(cases)


def check():
    modules.build(target='skarn')
    data = (c.c_uint64 * 128)(*range(128))
    sums = [((c.addressof(data), n), sum(range(n))) for n in range(-1, 129)]
    fixtures = [(WORKROOT / 'Tests/skarn/sum.skn', sums), (WORKROOT / 'Tests/skarn/swap.skn', [((3, 7), 7)])]
    fixtures.append((WORKROOT / 'Tests/skarn/calls.skn', [((7, 13), 187), ((1, 2), 28)]))
    fixtures.append((WORKROOT / 'Tests/skarn/rotate.skn',
                     [((x, y), rotate(x, y)) for x, y in [(1, 3), (MASK, 0), (1 << 63, MASK)]]))
    flags = features()
    results = 0
    for fixture, cases in fixtures:
        for level in range(4):
            with TemporaryDirectory() as tmp:
                results += run(Path(tmp), fixture.read_bytes(), level, cases)
    for source, name, expected in branch_cases():
        if name.endswith('_sat'):
            with TemporaryDirectory() as tmp:
                cases = [(pair, expected(*pair)) for pair in SAT_BOUNDARIES]
                results += run(Path(tmp), source, 3, cases)
    for isa, feature in ((3, 'avx2'), (4, 'avx512f')):
        if feature in flags:
            with TemporaryDirectory() as tmp:
                results += run(Path(tmp), fixtures[0][0].read_bytes(), 3, sums, isa)
    for n in range(1, 17):
        params = ','.join(f'%x{i}:i64' for i in range(n))
        expr = '%x0'
        for i in range(1, n):
            expr = f'(sub (mul {expr},(iconst.i64 3)),%x{i})'
        code = f'fn @arg{n}({params})->i64{{^b: ret {expr}}}'.encode()
        args = list(range(13, 13 + n))
        expected = args[0]
        for value in args[1:]:
            expected = 3 * expected - value
        for level in range(4):
            with TemporaryDirectory() as tmp:
                results += run(Path(tmp), code, level, [(args, expected)])
    print(f'{results} Win64 ABI cases passed using COFF code')


if __name__ == '__main__':
    check()
