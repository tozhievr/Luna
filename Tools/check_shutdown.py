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


LOCALS = r"""import Luna.IO;

struct Log
{
    char c;
    ~Log() { luna::io::Write(&c, 1); }
};

Log first{'A'};
Log second{'B'};

int enter(int code)
{
    if (code == 1)
    {
        static Log one{'X'};
        return 20;
    }
    if (code == 2)
    {
        static Log two{'Y'};
        return 22;
    }
    static Log never{'?'};
    return 0;
}

extern "C" int run()
{
    Log local{'C'};
    int result = enter(2);
    enter(2);
    return result + enter(1);
}
"""


NESTED = r"""import Luna.IO;
struct Scope
{
    char c;
    ~Scope() { luna::io::Write(&c, 1); }
};
Scope begin{'A'};
int probe()
{
    static Scope mark{'J'};
    return 42;
}
struct Root
{
    int value;
    Root() : value(probe()) {}
    ~Root() { luna::io::Write("X", 1); }
};
Root root;
Scope end{'B'};
extern "C" int run()
{
    return root.value;
}
"""

ZERO = r"""import Luna.IO;
struct Counter
{
    int n;
    ~Counter() { luna::io::Number(n); }
};
extern "C" int run()
{
    static Counter count{};
    count.n = 42;
    return count.n;
}
"""

CASES = ((GLOBALS, b'CBA'), (LOCALS, b'CXYBA'), (NESTED, b'BXJA'), (ZERO, b'42'))


def explicit_exit(folder, driver, sdk):
    source = r'''import std;
void finish() { std::println("complete"); }
int main()
{
    if (std::atexit(finish)) return 1;
    std::print("started ");
    TERMINATE
}
'''
    cases = (('return 42;', b'started complete\n'), ('std::exit(42);', b'started complete\n'), ('std::_Exit(42);', b''))
    for terminate, expected in cases:
        exe = folder / 'exit'
        out = folder / 'out'
        execute(folder, driver, '-O3', f'--stdlib-dir={sdk}/Luna', '-e',
                source.replace('TERMINATE', terminate), '-o', exe)
        with out.open('wb') as writer:
            result = subprocess.run([exe], stdout=writer, timeout=10)
        assert result.returncode == 42 and out.read_bytes() == expected, terminate


def check(folder, driver, sdk):
    explicit_exit(folder, driver, sdk)
    caller = folder / 'caller.c'
    caller.write_text('int run(void); int main(void) { return run(); }\n')
    options = (driver, '-I', sdk / 'Linux')
    for level in range(4):
        for code, expected in CASES:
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
