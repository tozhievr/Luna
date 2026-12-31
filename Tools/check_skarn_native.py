"""Build and exercise Skarn without the bootstrap compiler."""
from pathlib import Path
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute, check_image


def check(temp):
    compiler = ROOT / 'build/luna'
    fixtures = sorted((ROOT / 'Tests/skarn').glob('*.cpp'))
    for driver, name in [('Skarn/Driver', 'skarn'), ('Skarn/Fit', 'fit'), ('Bridge/Lower', 'lower')]:
        target = temp / name
        execute(ROOT, compiler, '-I', 'Sources', '-I', 'SDK/Luna',
                f'Sources/Driver/{driver}.cpp', 'SDK/Linux/Stdio.cpp', '-o', target)
        check_image(target)
        assert target.read_bytes() == (ROOT / 'build/native' / name).read_bytes()
    frontend = temp / 'lunac'
    execute(ROOT, compiler, '-I', 'Sources', '-I', 'SDK/Linux', '-I', 'SDK/Luna',
            '-I', 'SDK/NextOS/ABI/Sources', '-I', 'SDK/NextOS/Contracts/Sources',
            'Sources/Driver/Luna.cpp', '-o', frontend)
    check_image(frontend)
    assert frontend.read_bytes() == (ROOT / 'build/native/lunac').read_bytes()
    unit = temp / 'Scale.cpp'
    unit.write_text('long Scale(long x,long y){return (x+3)*y;}')
    execute(temp, frontend, '--check', unit)
    obj = execute(temp, frontend, '--emit=obj', unit).stdout
    assert obj.startswith(b'\x7fELF') and obj == execute(
        temp, frontend, '--emit=obj', data=unit.read_bytes()).stdout
    bad = execute(temp, frontend, '--check', data=b'int main(){return Missing;}', status=1)
    assert b'Missing' in bad.stderr
    expression = execute(temp, './lower', data=b'sx,\n3 * (x - 1) + x').stdout
    assert execute(temp, './skarn', data=b'r3\n1 7 0\n' + expression).stdout.strip() == b'25'
    assert execute(temp, './fit', data=b'1 2 3 4 5 5 1\n').stdout.split()[0] == b'1'
    for level in range(4):
        for path in fixtures:
            execute(ROOT, compiler, f'-O{level}', '-I', 'Sources', '-I', 'SDK/Luna',
                    path.relative_to(ROOT), '-o', temp / 'fixture')
            execute(temp, './fixture')
        print(f'Native Skarn O{level} passed {len(fixtures)} tests')
    source = temp / 'Types.cpp'
    source.write_text('import std.types; int main(){return std::to_integer<int>(static_cast<std::byte>(42));}')
    execute(ROOT, compiler, '-I', 'SDK/Luna', source, '-o', temp / 'types')
    execute(temp, './types', status=42)


if __name__ == '__main__':
    with TemporaryDirectory() as directory:
        check(Path(directory))
