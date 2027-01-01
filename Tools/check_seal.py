"""Exercise only freshly compiled SEAL/X and SEAL/L fixtures in a Linux ABI harness."""
import ctypes as c
import mmap
import os
from pathlib import Path
from struct import unpack_from
from tempfile import TemporaryDirectory

from .check_linux import ROOT, execute


def run_fixture(image):
    # The reference validator already checked the schema and image tree.
    tables = {}
    for i in range(unpack_from('<I', image, 20)[0]):
        kind, stride, count, offset, size = unpack_from('<H2xIQQQ', image, 64 + i * 32)
        assert count * stride == size
        tables[kind] = [offset + j * stride for j in range(count)]
    assert set(tables) == {1, 2, 9, 12, 13}
    regions = [unpack_from('<H6xQQQQ', image, row) for row in tables[2]]
    entry = unpack_from('<Q', image, tables[9][0])[0]
    assert entry == unpack_from('<Q', image, tables[12][0])[0]
    assert regions[0][0:2] == (1, entry)
    assert image[regions[0][3]:regions[0][3]+4] == bytes.fromhex('f30f1efa')
    cursor = entry
    for row in tables[13]:
        start, end, reg, delta, ret, fp = unpack_from('<QQB3xiii', image, row)
        assert cursor == start < end and ret == -8
        assert (reg, delta, fp) in ((0, 8, -2**31), (0, 16, -2**31), (0, 16, -16), (1, 16, -16))
        cursor = end
    assert cursor == entry + regions[0][2]
    span = regions[-1][1] + regions[-1][2]
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
    with mmap.mmap(-1, span, prot=3) as area:
        base = c.addressof(c.c_char.from_buffer(area))
        for kind, rva, size, offset, used in regions:
            area[rva:rva + used] = image[offset:offset + used]
            if protect(base + rva, size, {1: 5, 2: 1, 4: 3, 5: 3}[kind]):
                raise OSError('mapping failed')
        start = c.CFUNCTYPE(c.c_int, c.c_void_p)(base + entry)
        block = (c.c_uint64 * 11)(1, 1)
        status = start(c.byref(block))
        assert status == 0 and block[6] == block[8] == 0, status
    return [region[0] for region in regions]


def run_library(image):
    # Only the known, one-region Sum example verified just above in check().
    rows = {}
    for i in range(unpack_from('<I', image, 20)[0]):
        kind, stride, count, offset, size = unpack_from('<H2xIQQQ', image, 64 + i * 32)
        assert count * stride == size
        rows[kind] = [offset + j * stride for j in range(count)]
    assert set(rows) == {1, 2, 3, 4, 5, 6, 9, 12, 13}
    assert len(rows[2]) == len(rows[5]) == len(rows[6]) == len(rows[9]) == 1
    base, span, offset, used = unpack_from('<QQQQ', image, rows[2][0] + 8)
    entry, kind = unpack_from('<QH', image, rows[9][0])
    assert kind == 3 and entry == base and image[rows[6][0] + 44] == 1
    assert image[offset:offset+4] == bytes.fromhex('f30f1efa')
    assert unpack_from('<Q', image, rows[12][0])[0] == entry
    with mmap.mmap(-1, span, prot=3) as area:
        area[:used] = image[offset:offset+used]
        code = c.addressof(c.c_char.from_buffer(area))
        protect = c.CDLL(None).mprotect
        protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
        assert protect(code, span, 5) == 0
        service = c.CFUNCTYPE(c.c_int, c.c_void_p)(code)
        values = (c.c_uint32 * 2)(17, 25)
        answer = c.c_uint32(0)
        frame = (c.c_uint64 * 11)(1, 1, 0, c.addressof(values), 8, c.addressof(answer), 4)
        assert service(c.byref(frame)) == 0 and answer.value == 42 and frame[6] == (4 << 32) + 4
        frame[4], frame[6], answer.value = 7, 4, 0
        assert service(c.byref(frame)) == 3 and answer.value == 0 and frame[6] == 4


def check(directory):
    base = ROOT / 'SDK/Frameworks'
    if not (base / 'SEAL/Sources').is_dir():
        base = Path.home() / 'interception/Projects/Frameworks'
    sdk = os.environ.get('SEAL_SOURCES', str(base / 'SEAL/Sources'))
    crypto = os.environ.get('CRYPTOGRAPHY_SOURCES', str(Path(sdk).parents[1] / 'Cryptography/Sources'))
    verify = ROOT / 'build/seal-verify'
    publisher = execute(ROOT, verify, 'publisher').stdout.decode()
    compiler = ROOT / 'build/luna-seal'
    minimal = directory / 'minimal'
    execute(ROOT, ROOT / 'build/luna', '-I', sdk, '-I', crypto, '-I', 'SDK/Linux',
            'Tests/Seal/Minimal.cpp', '-o', minimal)
    reference = execute(ROOT, verify, 'reference', 'minimal').stdout
    assert len(reference) == 11736 and execute(ROOT, minimal).stdout == reference
    print('Minimal X matches the SEAL reference byte for byte')
    output = directory / 'test.seal'
    for level in range(4):
        for name, kinds in [('Examples/Seal/Main.cpp', [1]), ('Tests/Seal/Data.cpp', [1, 2, 4, 5]),
                            (str(directory / 'Large.cpp'), [1])]:
            args = [compiler, f'-O{level}', '-I', sdk, '-I', crypto, 'dev.luna.test', publisher, '1', name, output]
            execute(ROOT, *args)
            image = output.read_bytes()
            execute(ROOT, *args)
            assert image == output.read_bytes()
            execute(ROOT, verify, data=image)
            assert run_fixture(image) == kinds
            if name.endswith('Large.cpp'):
                assert unpack_from('<Q', image, 384 + 24)[0] > 4096
    bad = directory / 'Bad.cpp'
    bad.write_text('int start(int x){return x;}')
    execute(ROOT, compiler, 'x', publisher, '1', bad, output, status=1)
    execute(ROOT, compiler, 'x', publisher, '0', bad, output, status=64)
    execute(ROOT, compiler, 'x', publisher, '18446744073709551616', bad, output, status=64)
    execute(ROOT, compiler, 'x', '0'*64, '1', bad, output, status=64)
    assert output.read_bytes() == image
    print('SEAL/X O0..O3 passed, 12 deterministic images, reference signing, policy and START')
    for level in range(4):
        args = [compiler, f'-O{level}', '-I', sdk, '-I', crypto, '--library', 'dev.luna.example.v1',
                'dev.luna.example', publisher, '1', 'Examples/Seal/Library.cpp', output]
        execute(ROOT, *args)
        image = output.read_bytes()
        execute(ROOT, *args)
        assert output.read_bytes() == image
        execute(ROOT, verify, 'library', data=image)
        execute(ROOT, verify, data=image, status=7)
        run_library(image)
    print('SEAL/L O0..O3 passed, 4 deterministic libraries, schema, policy and typed SYNC call')


if __name__ == '__main__':
    with TemporaryDirectory() as temp:
        directory = Path(temp)
        functions = ['int f0(){return 0;}']
        functions += [f'int f{i}(){{return f{i-1}();}}' for i in range(1, 45)]
        (directory / 'Large.cpp').write_text('\n'.join(functions + ['int start(void* p){return f44();}']))
        check(directory)
