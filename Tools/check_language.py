"""Compile and execute portable language examples with only the Native driver."""
from pathlib import Path
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


def check(folder, driver):
    def accepts(source, revision=29):
        return execute(folder, driver, f'--std={revision}', '--check', '-e', source)

    def rejects(source, revision=29):
        error = execute(folder, driver, f'--std={revision}', '--check', '-e', source, status=1)
        assert error.stderr and not error.stdout, (source, error)

    def program(source, status=42, revision=29):
        accepts(source, revision)
        for level in (0, 3):
            execute(folder, driver, f'--std={revision}', f'-O{level}', '-e', source, '-o', 'sample')
            execute(folder, folder / 'sample', status=status)

    program("static_assert(0o17 == 15); int main(){return 0O5'2u;}")
    program('int main(){return 052;}', revision=26)
    rejects('static_assert(0o17 == 15);', 26)
    for invalid in ('0o', '0O9', '0o88', '0ou', "0o7''3", '0b', '0x'):
        rejects(f'int main(){{return {invalid};}}')

    program("""int main(){
        int x [[indeterminate]];
        int a [[maybe_unused]][2] [[maybe_unused]] {20,22};
        x = a[0] + a[1];
        return x;
    }""", revision=26)
    rejects('int main(){int a[[indeterminate]; return 42;}')

    print('Native language checks passed')


if __name__ == '__main__':
    with TemporaryDirectory(prefix='luna-language-') as directory:
        check(Path(directory), ROOT / 'build/luna')
