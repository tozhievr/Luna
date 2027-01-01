"""Run nested nonlocal jumps and inspect the saved x86-64 calling convention."""
from argparse import ArgumentParser
from pathlib import Path
import re
import shutil
import subprocess
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


PROGRAM = """import std.io;
std::jmp_buf outer;
std::jmp_buf inner;
int count;
void deeper(int n)
{
    if (n) deeper(n - 1);
    else std::longjmp(inner, 0);
}
int main()
{
    switch (std::setjmp(outer))
    {
        case 0:
            switch (std::setjmp(inner))
            {
                case 0: deeper(9); return 1;
                case 1: ++count; std::longjmp(inner, -17); return 2;
                case -17: ++count; std::longjmp(outer, 42); return 3;
            }
            return 4;
        case 42: return count == 2 ? 0 : 5;
    }
    return 6;
}
"""


def check(folder, driver, sdk, wine=False):
    source = folder / 'Jump.cpp'
    source.write_text(PROGRAM)
    llvm = shutil.which('llvm-objdump')
    decoder = llvm or shutil.which('objdump')
    if not decoder:
        raise RuntimeError('Nonlocal jump checks require an object disassembler')
    platforms = ('linux', 'windows', 'macos', 'nextos') if llvm else ('linux', 'nextos')
    if wine and not llvm:
        raise RuntimeError('Use llvm-objdump for the Win64 calling convention check')
    for std in (26, 29):
        options = (driver, f'--std={std}', f'--stdlib-dir={sdk}')
        for level in range(4):
            for platform in platforms:
                args = (*options, f'--target={platform}', f'-O{level}', source)
                obj = folder / 'Jump.o'
                execute(folder, *args, '-c', '-o', obj)
                code = execute(folder, decoder, '-d', obj).stdout.decode()
                assert re.search(r'jmp\w*\s+\*(?:0x38|56)\(%r10\)', code), code
                assert not re.search(r'\b[mls]fence\b', code), code
                if platform == 'windows':
                    for reg in range(6, 16):
                        assert code.count(f'%xmm{reg}') == 2, code
                    for insn in ('stmxcsr', 'ldmxcsr', 'fnstcw', 'fldcw'):
                        assert insn in code, code
                    if wine:
                        exe = folder / 'Jump.exe'
                        execute(folder, *args, '-o', exe)
                        subprocess.run(['wine', exe], cwd=folder, check=True, timeout=45)
                if platform == 'linux':
                    program = folder / 'Jump'
                    execute(folder, *args, '-o', program)
                    execute(folder, program)
        for invalid in ('[[luna_context]] int setjmp(int*) noexcept;',
                        '[[luna_context]] void longjmp(void*, int) noexcept;',
                        '[[luna_context]] int f() noexcept {return 0;}'):
            result = execute(folder, *options, '--check', '-e', invalid, status=1)
            assert b'invalid native jump function declaration' in result.stderr, result.stderr
        print(f'C++{std} O0..O3 nonlocal jumps passed on Linux, objects for {platforms}, Wine={wine}')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'SDK/Luna')
    parser.add_argument('--wine', action='store_true')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-jumps-') as folder:
        check(Path(folder), args.driver.resolve(), args.sdk.resolve(), args.wine)
