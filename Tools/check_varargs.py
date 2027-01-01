"""Check a Native caller against the system C compiler's SysV va_list."""
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


CALLER = """extern "C" int consume(int n, ...);
extern "C" int test_varargs()
{
    return consume(42, true, 0.75f, 'x', 15.5, 1234ll, 5, 6, 7, 8, 9);
}
"""

CALLEE = """#include <stdarg.h>
extern int test_varargs(void);
int consume(int n, ...)
{
    va_list ap;
    va_start(ap, n);
    if (n != 42 || va_arg(ap, int) != 1 || va_arg(ap, double) != 0.75 ||
        va_arg(ap, int) != 'x' || va_arg(ap, double) != 15.5 ||
        va_arg(ap, long long) != 1234) return 1;
    for (int i = 5; i <= 9; ++i)
        if (va_arg(ap, int) != i) return 2;
    va_end(ap);
    return 0;
}
int main(void) { return test_varargs(); }
"""


def check(folder):
    (folder / 'caller.cpp').write_text(CALLER)
    (folder / 'callee.c').write_text(CALLEE)
    for level in (0, 3):
        execute(folder, ROOT / 'build/luna', f'-O{level}', '-c', 'caller.cpp', '-o', 'caller.o')
        subprocess.run(['cc', '-O2', '-no-pie', 'callee.c', 'caller.o', '-o', 'test'],
                       cwd=folder, check=True)
        execute(folder, folder / 'test')
    print('Native to SysV C variadic calls passed')


if __name__ == '__main__':
    with TemporaryDirectory(prefix='luna-varargs-') as directory:
        check(Path(directory))
