"""Check zero-initialized inline data shared between separate object files."""
from argparse import ArgumentParser
from pathlib import Path
import shutil
import subprocess
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute

SOURCE = r"""extern "C" inline long long shared[4]{};
extern "C" int SAMPLE()
{
    shared[1] += 19;
    ++shared[3];
    return shared[1] + shared[3] * 2;
}
"""


def check(folder, driver):
    for target in ('linux', 'windows', 'macos'):
        parts = []
        for i in (1, 2):
            path = folder / f'{target}-{i}.o'
            parts.append(path)
            execute(folder, driver, f'--target={target}', '--std=29', '-O3', '-c', '-e',
                    SOURCE.replace('SAMPLE', f'Part{i}'), '-o', path)
            symbols = subprocess.check_output(['llvm-nm', path]).splitlines()
            symbol = b'_shared' if target == 'macos' else b'shared'
            assert any(line.split()[-2:] == [b'C', symbol] for line in symbols), symbols
        if target == 'linux':
            main = folder / 'main.c'
            main.write_text('int Part1(void), Part2(void);\n'
                            'int main(void) { if (Part1() != 21) return 1; return Part2(); }\n')
            exe = folder / 'test'
            subprocess.run(['cc', '-no-pie', main, *parts, '-o', exe], check=True)
            execute(folder, exe, status=42)
        elif target == 'windows' and shutil.which('lld-link'):
            subprocess.run(['lld-link', '/entry:Part1', '/nodefaultlib', '/subsystem:console',
                            '/out:test.exe', *parts], cwd=folder, check=True)
        elif target == 'macos' and shutil.which('ld64.lld'):
            subprocess.run(['ld64.lld', '-arch', 'x86_64', '-platform_version', 'macos',
                            '11.0', '11.0', '-e', '_Part1', '-o', 'test.mac', *parts],
                           cwd=folder, check=True)
    (folder / 'Store.ixx').write_text(
        'export module Store; export extern "C" inline int counters[256]{};')
    for read in ('42', 'counters[0]'):
        path = folder / 'use.o'
        execute(folder, driver, '-I', folder, '-c', '-e',
                'import Store; extern "C" int get() {return ' + read + ';}', '-o', path)
        symbols = subprocess.check_output(['llvm-nm', path])
        assert (b' C counters' in symbols) == (read != '42'), symbols
    print('Inline data shared on Linux, common symbols in ELF, COFF and Mach-O')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-shared-') as output:
        check(Path(output), args.driver.resolve())
