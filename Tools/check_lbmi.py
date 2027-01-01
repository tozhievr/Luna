"""Compile and consume LBMI archives with the self-hosted Native driver alone."""
from hashlib import sha256
from pathlib import Path
from struct import pack, unpack_from
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


def field(data):
    return pack('<Q', len(data)) + data


def seal(data):
    return data + sha256(data).hexdigest().encode()


def legacy(version, last=2, *, fence=False):
    """A declaration-only module with one block of executable LMIR v1."""
    def instruction(op, tag, output, a=0, b=0):
        return pack('<BBBBIIIIQ', op, tag, 0, 0, output, a, b, 0, 0)

    signature = b'export module Old; export int Twice(int x);'
    profile = b'linux:1:0:false:false'
    code = (b'LMIR' + pack('<3I', 1, 1, 5) + b'Twice' + pack('<I', 1)
            + pack('<IBBBBIIII', 0, 1, 1, 0, 1, 0, 1, 0, 0)
            + pack('<3I', 0, 0, 1) + pack('<IBBI', 0, 4, 0, 1)
            + pack('<I', 2) + pack('<BI', 4, 0) + pack('<BI', 4, 1)
            + pack('<I', 3 + fence) + instruction(2, 4, 0) + instruction(5, 4, 1)
            + (instruction(43, 0, 0xffffffff) if fence else b'')
            + instruction(52, 0, 0xffffffff, 1)
            + (pack('<7I', 1, 4, 0, 1, 2, 3, 0) if fence else pack('<6I', 1, 3, 0, 1, last, 0)))
    header = b'LBMI' + pack('<I', version) + field(profile)
    if version == 2:
        directory = pack('<Q', 1) + field(b'Old') + field(signature) + pack('<Q', 1)
    else:
        directory = (pack('<4Q', 0xaa50f1ebf6b271c0, 1, len(code), 0) + field(b'Old')
                     + pack('<4Q', len(signature), len(signature), 0, 0) + signature)
    return seal(header + directory + code)


def implementations(folder, driver):
    (folder / 'api').mkdir()
    (folder / 'src').mkdir()
    primary = folder / 'api/Export.cppm'
    body = folder / 'src/Impl.cpp'
    user = folder / 'Main.cpp'
    api = 'export module Arith; int scale(){return 2;} export int Twice(int);'
    impl = 'module Arith; int Twice(int n){return n*scale();}'
    call = 'import Arith; int main(){return Twice(21);}'
    units = ['Main.cpp', 'src/Impl.cpp', 'api/Export.cppm']

    def run(*args, status=0):
        return execute(folder, driver, f'--std={revision}', *args, status=status)

    def program(*args):
        run(*args, '-o', 'impl')
        execute(folder, folder / 'impl', status=42)

    for revision in (26, 29):
        primary.write_text(api)
        body.write_text(impl)
        user.write_text(call)
        program(*units)
        program(*reversed(units))
        run('--emit=bmi', units[-1], '-o', 'Arith.bmi')
        primary.unlink()
        mapping = '-fmodule-file=Arith=Arith.bmi'
        program(mapping, *units[:2])
        program(mapping, *reversed(units[:2]))
        (folder / 'Arith.ixx').write_text(api)
        program('-I', '.', *reversed(units[:2]))
        (folder / 'Arith.ixx').unlink()
        primary.write_text(api)
        (folder / 'Other.cpp').write_text('int Twice(int n){return n;}')
        program('Other.cpp', *units)
        (folder / 'Other.cpp').write_text(impl)
        assert b'duplicate external' in run('Other.cpp', *units, '-o', 'dup', status=1).stderr
        user.write_text('import Arith; int main(){return scale();}')
        assert b'unresolved' in run(*units, '-o', 'hidden', status=1).stderr
        user.write_text(call)
        primary.write_text(api.replace('int scale', 'static int scale'))
        assert b'unresolved' in run(*units, '-o', 'local', status=1).stderr
        primary.write_text(api + ' module :private; int i;')
        assert b'private fragment' in run('--check', *units, status=1).stderr
        primary.write_text(api)
        for text, diagnostic in [
            ('export import Arith;', b'cannot export'),
            ('int f(); export int Twice(int);', b'cannot export'),
            ('import Arith;', b'already imports'),
            ('long Twice(int n){return n;}', b'incompatible'),
            ('int Twice(int n) noexcept {return n;}', b'exception specification'),
        ]:
            body.write_text('module Arith; ' + text)
            assert diagnostic in run('--check', *units, status=1).stderr
        body.write_text(impl)
        assert b'not an interface' in run(mapping, '--emit=bmi', units[1], '-o', 'bad.bmi', status=1).stderr
        primary.write_text(api.replace('int scale(){return 2;}', 'extern int scale;'))
        body.write_text('module; module Arith; int scale=2; int Twice(int n){return n*scale;}')
        program(*units)
        primary.write_text('export module Arith; export int Twice(int);')
        body.write_text('module Arith; import :detail; int Twice(int n){return n*scale();}')
        (folder / 'Part.ixx').write_text('export module Arith:detail; export int scale(){return 2;}')
        program(*units, 'Part.ixx')


def check(folder):
    driver = ROOT / 'build/luna'
    implementations(folder, driver)

    def run(*args, status=0):
        return execute(folder, driver, '--std=29', *args, status=status)

    def program(mapping):
        run(mapping, 'Use.cpp', '-o', 'use')
        execute(folder, folder / 'use', status=42)

    source = folder / 'Base.ixx'
    source.write_text('export module Base;\n'
                      'export int Twice(int x) { return x * 2; }\n'
                      'export long Twice(long x) { return x + 9; }\n'
                      'export template<class T> T Identity(T x) { return x; }\n'
                      + '// repeated source line for block compression\n' * 128)
    run('--check', 'Base.ixx')
    run('--emit=bmi', 'Base.ixx')
    base = (folder / 'Base.bmi').read_bytes()
    assert base[:8] == b'LBMI\x03\x00\x00\x00' and seal(base[:-64]) == base
    assert len(base) < source.stat().st_size
    run('--emit=bmi', 'Base.ixx', '-o', 'again.bmi')
    assert (folder / 'again.bmi').read_bytes() == base
    source.unlink()
    mapping = '-fmodule-file=Base=Base.bmi'
    user = folder / 'Use.cpp'
    user.write_text('import Base; int main() { return Identity(Twice(21)); }')
    program(mapping)
    run(mapping, '--check', 'Use.cpp')
    assert b'revision' in run('--std=26', mapping, '--check', 'Use.cpp', status=1).stderr
    assert b'platform' in run('--target=windows', mapping, '--check', 'Use.cpp', status=1).stderr
    (folder / 'Bad.ixx').write_text('export module Bad; export int f() { return undeclared(); }')
    assert b'unresolved' in run('--check', 'Bad.ixx', status=1).stderr

    wrapper = folder / 'Facade.ixx'
    wrapper.write_text('export module Facade; export import Base;')
    run(mapping, '--emit=bmi', 'Facade.ixx', '-o', 'Full.bmi')
    run(mapping, '--emit=bmi', '--bmi-thin', 'Facade.ixx')
    wrapper.unlink()
    user.write_text('import Facade; int main(){return Twice(21);}')
    thin = '-fmodule-file=Facade=Facade.bmi'
    program(thin)
    (folder / 'Base.bmi').unlink()
    program('-fmodule-file=Facade=Full.bmi')
    run(thin, '--check', 'Use.cpp', status=1)
    source.write_text('export module Base; export int Twice(int x) { return x; }')
    run('--emit=bmi', 'Base.ixx')
    source.unlink()
    assert b'stale' in run(thin, '--check', 'Use.cpp', status=1).stderr

    user.write_text('import Base; int main(){return Twice(21);}')
    (folder / 'Base.bmi').write_bytes(base[:-1] + b'!')
    assert b'digest' in run(mapping, '--check', 'Use.cpp', status=1).stderr
    schema = 16 + unpack_from('<Q', base, 8)[0]
    (folder / 'Base.bmi').write_bytes(seal(base[:schema] + bytes(8) + base[schema + 8:-64]))
    assert b'schema' in run(mapping, '--check', 'Use.cpp', status=1).stderr

    for version in (2, 3):
        user.write_text('import Old; int main(){return Twice(21);}')
        archive = folder / 'Old.bmi'
        archive.write_bytes(legacy(version))
        old = '-fmodule-file=Old=Old.bmi'
        program(old)
        wrapper.write_text('export module Facade; export import Old;')
        run(old, '--emit=bmi', 'Facade.ixx')
        archive.unlink()
        wrapper.unlink()
        user.write_text('import Facade; int main(){return Twice(21);}')
        program(thin)
        archive.write_bytes(legacy(version, 8))
        user.write_text('import Old; int main(){return Twice(21);}')
        assert b'LMIR' in run(old, '--check', 'Use.cpp', status=1).stderr
        archive.write_bytes(legacy(version, fence=True))
        assert b'ambiguous LMIR v1 fence' in run(old, 'Use.cpp', '-o', 'untyped', status=1).stderr
        assert not (folder / 'untyped').exists()

    user.write_text('extern "C" int Answer(); int main(){return Answer();}')
    run('--target=macos', '-c', 'Use.cpp', '-o', 'Use.o')
    obj = (folder / 'Use.o').read_bytes()
    assert unpack_from('<4I', obj) == (0xfeedfacf, 0x01000007, 3, 1)
    assert b'_Answer\0' in obj and b'_main\0' in obj
    relocations, count = unpack_from('<2I', obj, 32 + 72 + 56)
    assert count and any(unpack_from('<I', obj, relocations + 8 * i + 4)[0] >> 28 == 2
                         for i in range(count))

    user.write_text('extern "C" int Answer(){return 42;}')
    for target, magic in [('linux', b'\x7fELF'), ('windows', b'\x64\x86')]:
        run('--target=' + target, '--emit=obj', '--npabi', 'Use.cpp', '-o', 'Use.o')
        obj = (folder / 'Use.o').read_bytes()
        assert obj.startswith(magic) and b'.npabi.info' in obj and b'NPABI\x01' in obj


if __name__ == '__main__':
    with TemporaryDirectory(prefix='luna-lbmi-') as tmp:
        check(Path(tmp))
    print('Native implementation units, LBMI v2/v3, LMIR, thin imports, integrity and NPABI passed')
