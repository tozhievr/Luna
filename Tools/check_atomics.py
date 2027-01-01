"""Inspect x86-64 object code for each memory order and both fence kinds."""
from argparse import ArgumentParser
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute

ORDERS = ('relaxed', 'consume', 'acquire', 'release', 'acq_rel', 'seq_cst')


def profile(folder, driver, disassembler, platform, revision, sdk_root):
    target = folder / 'orders.o'

    def code(source, level):
        execute(folder, driver, f'--std={revision}', f'--target={platform}', f'-O{level}', '-c',
                f'--stdlib-dir={sdk_root}', '-e', source, '-o', target)
        return execute(folder, disassembler, '-d', target).stdout.decode()

    count = 0
    for level in range(4):
        for kind in ('thread', 'signal'):
            for number, order in enumerate(ORDERS):
                expected = ['mfence'] if kind == 'thread' and order == 'seq_cst' else []
                for sdk in (False, True):
                    prelude = 'import std.concurrency;' if sdk else ''
                    operation = ('std::' if sdk else '__') + f'atomic_{kind}_fence'
                    argument = 'std::memory_order_' + order if sdk else str(number)
                    source = prelude + f'extern "C" void test(){{{operation}({argument});}}'
                    asm = code(source, level)
                    actual = re.findall(r'\b[mls]fence\b', asm)
                    assert actual == expected, (platform, revision, level, source, expected, asm)
                    count += 1
        asm = code('extern "C" void dynamic(int n){__atomic_thread_fence(n);}', level)
        assert re.search(r'cmp\w*\s+.*(?:0x0?5|\$5).*\n.*\bjne\b.*\n.*\bmfence\b', asm), asm
        assert re.findall(r'\b[mls]fence\b', asm) == ['mfence'], asm
        asm = code('extern "C" void signal(int n){__atomic_signal_fence(n);}', level)
        assert not re.search(r'\b[mls]fence\b', asm), asm
        asm = code('extern "C" int load(int* p){return __atomic_load_n(p,5);}'
                   'extern "C" void store(int* p,int n){__atomic_store_n(p,n,5);}', level)
        assert not re.search(r'\b[mls]fence\b', asm) and re.search(r'\bxchg\w*\b', asm), asm
        for order in (0, 3):
            asm = code(f'extern "C" void store(int* p,int n){{__atomic_store_n(p,n,{order});}}', level)
            assert not re.search(r'\b(?:[mls]fence|xchg\w*|lock)\b', asm), asm
        asm = code('extern "C" int increment(int* p){return __atomic_fetch_add(p,1,5);}', level)
        assert not re.search(r'\b[mls]fence\b', asm) and re.search(r'\block\b', asm), asm
        asm = code('import pal.sync; extern "C" void spin(){luna::pal::cpu_pause();}', level)
        assert re.search(r'\bpause\b', asm) and not re.search(r'\b[mls]fence\b', asm), asm
    print(f'{platform} C++{revision}: {count} constant fences, dynamic orders, load/store, RMW and pause passed')
    return count


def check(folder, driver, sdk_root=ROOT / 'SDK/Luna'):
    llvm = shutil.which('llvm-objdump')
    decoder = llvm or shutil.which('objdump')
    if not decoder:
        raise RuntimeError('The object-code check needs objdump or llvm-objdump')
    platforms = ('linux', 'windows', 'macos', 'nextos') if llvm else ('linux', 'nextos')
    if not llvm:
        print('Install llvm-objdump for Windows COFF and macOS Mach-O checks')
    count = sum(profile(folder, driver, decoder, platform, revision, sdk_root)
                for platform in platforms for revision in (26, 29))
    print(f'Native atomic codegen passed {count} constant fences across {len(platforms)} targets at O0..O3')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'SDK/Luna')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-atomics-') as directory:
        check(Path(directory), args.driver.resolve(), args.sdk.resolve())
