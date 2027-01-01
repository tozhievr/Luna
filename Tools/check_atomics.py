"""Inspect x86-64 object code for each memory order and both fence kinds."""
from pathlib import Path
import re
import shutil
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute

ORDERS = ('relaxed', 'consume', 'acquire', 'release', 'acq_rel', 'seq_cst')


def check(folder, driver):
    disassembler = shutil.which('objdump') or shutil.which('llvm-objdump')
    if not disassembler:
        raise RuntimeError('The object-code check needs objdump or llvm-objdump')
    target = folder / 'orders.o'

    def code(source, level):
        execute(folder, driver, '--std=29', '--target=linux', f'-O{level}', '-c',
                f'--stdlib-dir={ROOT / "SDK/Luna"}', '-I', ROOT / 'SDK/Linux',
                '-e', source, '-o', target)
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
                    assert actual == expected, (level, source, expected, asm)
                    count += 1
        asm = code('extern "C" void dynamic(int n){__atomic_thread_fence(n);}', level)
        assert re.search(r'cmp\w*\s+.*(?:0x0?5|\$5).*\n.*\bjne\b.*\n.*\bmfence\b', asm), asm
        asm = code('extern "C" void signal(int n){__atomic_signal_fence(n);}', level)
        assert not re.search(r'\b[mls]fence\b', asm), asm
        asm = code('extern "C" int load(int* p){return __atomic_load_n(p,5);}'
                   'extern "C" void store(int* p,int n){__atomic_store_n(p,n,5);}', level)
        assert not re.search(r'\b[mls]fence\b', asm) and re.search(r'\bxchg\w*\b', asm), asm
        asm = code('import pal.sync; extern "C" void spin(){luna::pal::cpu_pause();}', level)
        assert re.search(r'\bpause\b', asm) and not re.search(r'\b[mls]fence\b', asm), asm
    print(f'Native atomic codegen passed {count} constant fences, dynamic orders and load/store at O0..O3')


if __name__ == '__main__':
    with TemporaryDirectory(prefix='luna-atomics-') as directory:
        check(Path(directory), ROOT / 'build/luna')
