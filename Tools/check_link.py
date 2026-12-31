"""Exercise streaming ELF and PE links, incremental updates and failed publication."""
import ctypes as c
from pathlib import Path
from tempfile import TemporaryDirectory
import subprocess

from . import modules
from .link_cli import MACHINES, link, previous, run, identity
from .link_cache import Index
from .config import build_dir
from .skarn_cli import assemble, invoke
from .check_skarn import require

START = {
    'x86_64': 'call value\n mov %eax, %edi\n mov $60, %eax\n syscall',
    'aarch64': 'bl value\n mov x8, #93\n svc #0',
    'riscv64': 'call value\n li a7, 93\n ecall',
}


def function(target, name, value):
    source = f'fn @{name}()->i64{{^entry: ret (iconst.i64 {value})}}'.encode()
    if target == 'x86_64':
        return invoke('o', source, 3)
    return assemble(target, invoke('a' if target == 'aarch64' else 'v', source, 3))


async def check(root, target):
    start, value, dead, image = (root / name for name in ('entry.o', 'value.o', 'dead.o', 'app'))
    command = [image] if target == 'x86_64' else ['qemu-' + target, image]
    start.write_bytes(assemble(target, ('.text\n.globl _start\n_start:\n' + START[target] + '\n').encode()))
    value.write_bytes(function(target, 'value', 42))
    dead.write_bytes(function(target, 'dead', 7))
    objects = [value, dead, start]

    def verify(result):
        status = subprocess.run(command, timeout=5).returncode
        require(status == result, (target, result, status))

    stats = await link(objects, image, target, clean=True)
    require(stats == dict(live=2, removed=1, written=2, scanned=3), stats)
    verify(42)
    inode = image.stat().st_ino
    stats = await link(objects[::-1], image, target)
    require(stats['written'] == stats['scanned'] == 0 and inode == image.stat().st_ino, stats)
    value.write_bytes(function(target, 'value', 13))
    stats = await link(objects, image, target)
    require(stats['written'] == stats['scanned'] == 1, stats)
    verify(13)
    worker = identity((build_dir(29) / 'link/link').stat())
    index = Index(image, MACHINES[target], worker, False)
    require(len(index.records) == 3, 'object index missing')
    index.path.write_bytes(b'corrupt')
    stats = await link(objects, image, target)
    require(stats['scanned'] == 3 and not stats['written'], stats)
    # Tampering with the output invalidates the fast path and rewrites only
    # the damaged live slot from its original object.
    with image.open('r+b') as stream:
        stream.seek(4096)
        stream.write(b'\0' * 16)
    stats = await link(objects, image, target)
    require(stats['scanned'] == 0 and stats['written'] == 1, stats)
    verify(13)
    # Force relocation of a growing callee and a rewrite of its caller.
    expanded = '.text\n.globl value\n.space 512\nvalue:\n' + {
        'x86_64': 'mov $23, %eax\n ret', 'aarch64': 'mov x0, #23\n ret',
        'riscv64': 'li a0, 23\n ret'}[target]
    value.write_bytes(assemble(target, (expanded + '\n').encode()))
    stats = await link(objects, image, target)
    require(stats['written'] == 2, stats)
    verify(23)
    with image.open('rb') as file:
        require(len(previous(file, MACHINES[target])) == 2, target)
    if target == 'x86_64':
        # Cross a 64 KiB write boundary in the middle of the PC32 relocation.
        start.write_bytes(assemble(target, b'.text\n.globl _start\n.space 65533\n_start:\n'
                                  + START[target].encode() + b'\n'))
        value.write_bytes(assemble(target, expanded.replace('.space 512', '.space 2097152').encode() + b'\n'))
        stats = await link(objects, image, target, clean=True)
        verify(23)
        require(count_slots(image, target) == 2, 'large object layout')
        require((await link(objects, image, target))['written'] == 0, 'large no-op')
    before = image.read_bytes()
    dead.write_bytes(value.read_bytes())
    for bad in ([start], objects, [start, value, root / 'bad.o']):
        (root / 'bad.o').write_bytes(value.read_bytes()[:65])
        try:
            await link(bad, image, target)
        except ValueError:
            pass
        else:
            raise AssertionError((target, bad))
        require(image.read_bytes() == before, 'failed link replaced output')
    print(target, 'initial, no-op, update, growth, GC and rollback passed', flush=True)


def count_slots(image, target):
    with image.open('rb') as file:
        return len(previous(file, MACHINES[target]))


async def storage(root):
    obj, app = root / 'storage.o', root / 'storage'
    for section, value in [('.data', 41), ('.bss', 0)]:
        asm = f""".text
.globl _start
_start:
    mov val(%rip), %edi
    inc %edi
    mov %edi, val(%rip)
    mov $60, %eax
    syscall
{section}
.globl val
val: .long {value}
"""
        obj.write_bytes(assemble('x86_64', asm.encode()))
        await link([obj], app)
        require(subprocess.run([app], timeout=5).returncode == value + 1, section)
        try:
            await link([obj], app, entry='val')
        except ValueError:
            pass
        else:
            raise AssertionError('writable entry point accepted')
    print('ELF writable data, zero initialization and invalid entry rejection passed')


async def parallel(root):
    # A transitive chain makes all slots live and exercises several waves
    # of work per lane. A change to the leaf keeps every other slot intact.
    paths = []
    for i in range(48):
        name = f'func{i}'
        asm = f'.text\n.globl {name}\n{name}:\n call func{i+1}\n ret\n'
        path = root / f'{name}.o'
        path.write_bytes(assemble('x86_64', asm.encode()))
        paths.append(path)
    leaf = root / 'leaf.o'
    leaf.write_bytes(function('x86_64', 'func48', 13))
    paths.append(leaf)
    one, many = root / 'one', root / 'many'
    await link(paths, one, entry='func0', jobs=1)
    stats = await link(paths[::-1], many, entry='func0', jobs=16)
    require(stats['written'] == 49 and one.read_bytes() == many.read_bytes(), stats)
    leaf.write_bytes(function('x86_64', 'func48', 15))
    stats = await link(paths, many, entry='func0', jobs=16)
    require(stats['written'] == stats['scanned'] == 1, stats)
    print('49 live slots match at -j1 and -j16, one leaf rewritten')


async def windows(root):
    from .check_calls import CALLER, COMBINE
    from .check_skarn import native
    from .check_win64 import THUNK
    target = 'x86_64-windows'
    caller, callee, pe = (root / name for name in ('caller.obj', 'combine.obj', 'program.exe'))
    for level in range(4):
        caller.write_bytes(assemble(target, invoke('w', CALLER, level)))
        callee.write_bytes(assemble(target, invoke('w', COMBINE, level)))
        await link([callee, caller], pe, target, 'caller', clean=True)
        stats = await link([caller, callee], pe, target, 'caller')
        require(stats['written'] == 0, stats)
        info = subprocess.check_output(['llvm-readobj', '--unwind', pe])
        require(info.count(b'RuntimeFunction {') == 2 and info.count(b'PUSH_NONVOL reg=RDI') == 2, info)
        path = root / str(level)
        path.mkdir()
        blob = path / 'code'
        subprocess.run(['objcopy', '-O', 'binary', '-j', '.text', pe, blob], check=True)
        payload = THUNK + f'  .incbin "{blob}"\n.section .note.GNU-stack,"",@progbits\n'.encode()
        fn = native(path, 'run_fixture', payload, (c.POINTER(c.c_uint64),))
        for x, y in [(7, 13), (1, 2), (0, 0), (11, 97)]:
            require(fn((c.c_uint64 * 8)(x, y)) == 10 * x + 9 * y, (level, x, y))
    print('PE32+ COFF calls, unwind and no-op passed')


if __name__ == '__main__':
    modules.build(True, target='link')
    modules.build(target='skarn')
    for arch in START:
        with TemporaryDirectory() as tmp:
            run(check(Path(tmp), arch))
    with TemporaryDirectory() as tmp:
        run(windows(Path(tmp)))
    with TemporaryDirectory() as tmp:
        run(parallel(Path(tmp)))
        run(storage(Path(tmp)))
