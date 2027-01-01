"""Observe destructor order at normal Linux program termination."""
from argparse import ArgumentParser
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute

GLOBALS = r"""import Luna.IO;
struct Record {
    char byte;
    ~Record() {luna::io::Write(&byte,1);}
};
Record a{'A'};
Record b{'B'};
extern "C" int run(){Record c{'C'};return 42;}
"""


def check(folder, driver, sdk):
    caller = folder / 'caller.c'
    caller.write_text('int run(void); int main(void) { return run(); }\n')
    options = (driver, '-I', sdk / 'Linux')
    for level in range(4):
        for code, expected in ((GLOBALS, b'CBA'),):
            opt = f'-O{level}'
            obj = folder / 'unit.o'
            exe = folder / 'test'
            execute(folder, *options, opt, '-c', '--runtime=linux', '-e', code, '-o', obj)
            subprocess.run(['cc', '-no-pie', caller, obj, '-o', exe], check=True)
            result = execute(folder, exe, status=42)
            assert result.stdout == expected, (opt, 'external', result.stdout)
            main = 'int main() { return run(); }\n'
            execute(folder, *options, opt, '-e', code + main, '-o', exe)
            result = execute(folder, exe, status=42)
            assert result.stdout == expected, (opt, 'standalone', result.stdout)
    print('Static destruction and exit status passed on Linux O0..O3')


if __name__ == '__main__':
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    parser.add_argument('--sdk', type=Path, default=ROOT / 'SDK')
    args = parser.parse_args()
    with TemporaryDirectory(prefix='luna-shutdown-') as output:
        check(Path(output), args.driver.resolve(), args.sdk.resolve())
