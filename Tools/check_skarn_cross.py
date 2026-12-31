"""Assemble Skarn output and execute static Linux ELF files in QEMU user mode."""
import os
from pathlib import Path
import random
import struct
import subprocess
from tempfile import TemporaryDirectory
from .check_skarn import program, reference, require, branch_cases, SAT_BOUNDARIES
from .skarn_cli import invoke
from .config import WORKROOT
from . import modules


def execute(root, target, assembly, name, samples, pointer=False):
    arm = target == 'aarch64'
    lines = ['.text', '.globl _start', '_start:']
    for i, (x, y) in enumerate(samples):
        data = f'.D{i}'
        if arm:
            lines.extend([f'  adr x0, {data}', '  ldr x1, [x0]'])
            lines.append('  add x0, x0, #8' if pointer else '  ldr x0, [x0, #8]')
            lines.extend([f'  bl {name}', '  str x0, [sp, #-16]!', '  mov x1, sp',
                          '  mov x0, #1', '  mov x2, #8', '  mov x8, #64', '  svc #0', '  add sp, sp, #16'])
        else:
            lines.extend([f'  la a0, {data}', '  ld a1, 0(a0)'])
            lines.append('  addi a0, a0, 8' if pointer else '  ld a0, 8(a0)')
            lines.extend([f'  call {name}', '  addi sp, sp, -16', '  sd a0, 0(sp)', '  mv a1, sp',
                          '  li a0, 1', '  li a2, 8', '  li a7, 64', '  ecall', '  addi sp, sp, 16'])
    lines.extend(['  mov x0, #0', '  mov x8, #93', '  svc #0'] if arm else
                 ['  li a0, 0', '  li a7, 93', '  ecall'])
    lines.append('.balign 8')
    for i, (x, y) in enumerate(samples):
        values = x if pointer else [x]
        lines.append(f'.D{i}: .quad ' + ', '.join(map(str, [y, *values])))
    code = assembly + ('\n'.join(lines) + '\n').encode()
    obj = root / 'test.o'
    binary = root / 'test'
    mc = os.environ.get('LLVM_MC', '/usr/bin/llvm-mc')
    linker = os.environ.get('LD_LLD', '/usr/bin/ld.lld')
    flags = [] if arm else ['-mattr=+m']
    subprocess.run([mc, '-triple=' + target + '-linux', *flags, '-filetype=obj', '-o', obj],
                   input=code, check=True)
    subprocess.run([linker, '-static', '-o', binary, obj], check=True)
    data = subprocess.check_output(['qemu-' + target, binary], timeout=5)
    return struct.unpack('<' + 'Q' * len(samples), data)


def check():
    modules.build(target='skarn')
    rng = random.Random(20261223)
    cases = [((WORKROOT / 'Tests/skarn/sum.skn').read_bytes(), 'sum', None)]
    cases.extend(branch_cases())
    for i in range(12):
        code, sequence = program(rng, i)
        cases.append((code, f'case{i}', sequence))
    with TemporaryDirectory() as tmp:
        for target, mode in [('aarch64', 'a'), ('riscv64', 'v')]:
            count = 0
            for source, name, sequence in cases:
                if sequence:
                    samples = [(rng.getrandbits(64), rng.getrandbits(64)) for _ in range(12)]
                    if callable(sequence):
                        samples[0] = (0, 0)
                        if name.endswith('_sat'):
                            samples[:len(SAT_BOUNDARIES)] = SAT_BOUNDARIES
                        expected = tuple(sequence(x, y) for x, y in samples)
                    else:
                        expected = tuple(reference(sequence, x, y) for x, y in samples)
                else:
                    samples = [(list(range(1, 11)), i) for i in range(-1, 11)]
                    expected = tuple(sum(x[:max(0, y)]) for x, y in samples)
                for tier in range(4):
                    actual = execute(Path(tmp), target, invoke(mode, source, tier), name, samples, pointer=sequence is None)
                    require(actual == expected, (target, name, tier, actual, expected))
                    count += len(samples)
                if not sequence or callable(sequence):
                    pair = (0, 0)
                    if name == 'choose_eq':
                        pair = (0, 1)
                    assembly = invoke(mode.upper(), source, 2, pair)
                    require(execute(Path(tmp), target, assembly, name, samples, pointer=sequence is None) == expected, target)
                    count += len(samples)
            print(f'{target}: {count} QEMU results matched')


if __name__ == '__main__':
    check()
