"""Check bounded searches and lexicographic comparisons up to a guard page."""
from argparse import ArgumentParser
import ctypes as c
import mmap
from pathlib import Path
from tempfile import TemporaryDirectory

from .check_copies import FLAGS
from .check_cpu import inspect
from .check_floating import ROOT, compile_unit, section
from .check_linux import execute

SOURCE = '''extern "C" int compare(const char* a,const char* b,unsigned long long n) {
    return __builtin_memcmp(a,b,n);
}
extern "C" void* search(const char* a,int needle,unsigned long long n) {
    return __builtin_memchr(a,needle,n);
}
'''


def verify(lib):
    page = mmap.PAGESIZE
    protect = c.CDLL(None).mprotect
    protect.argtypes = [c.c_void_p, c.c_size_t, c.c_int]
    lib.search.argtypes = [c.c_void_p, c.c_int, c.c_size_t]
    lib.search.restype = c.c_void_p
    lib.compare.argtypes = [c.c_void_p, c.c_void_p, c.c_size_t]
    lib.compare.restype = c.c_int
    assert lib.search(None, 0, 0) is None and lib.compare(None, None, 0) == 0
    count = 2
    with mmap.mmap(-1, page * 4) as buf:
        base = c.addressof(c.c_char.from_buffer(buf))
        for end in (page, page * 3):
            assert protect(base + end, page, 0) == 0
        for n in (*range(194), 255, 256, 257, 4095, 4096):
            a, b = page - n, 3 * page - n
            buf[a:page] = buf[b:3 * page] = b'\x80' * n
            lhs, rhs = base + a, base + b
            assert lib.search(lhs, 0, n) is None
            assert lib.compare(lhs, rhs, n) == 0
            count += 2
            for i in range(0, n, 1 if n <= 257 else 29):
                buf[a + i] = 255
                if i + 1 < n:
                    buf[a + i + 1] = 0
                assert lib.search(lhs, -1, n) == lhs + i
                assert lib.search(lhs, 0x1ff, n) == lhs + i
                assert lib.compare(lhs, rhs, n) == 1
                assert lib.compare(rhs, lhs, n) == -1
                if i + 1 < n:
                    buf[a + i + 1] = 255
                    assert lib.search(lhs, 255, n) == lhs + i
                    buf[a + i + 1] = 128
                    count += 1
                buf[a + i] = 128
                count += 4
    return count


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument('--driver', type=Path, default=ROOT / 'build/luna')
    tool = parser.parse_args().driver.resolve()
    count = 0
    with TemporaryDirectory(prefix='luna-bytes-') as folder:
        path = Path(folder)
        available = inspect(path, tool)[2]
        for i, (flags, _, needed) in enumerate(FLAGS):
            width, _, mask = inspect(path, tool, *flags)
            if width == 512 and 'avx512bw' not in mask:
                width = 256
            asm, lib = compile_unit(path, f'bytes{i}', tool, flags, SOURCE, set(needed.split()) <= available)
            for name in ('compare', 'search'):
                code = section(asm, name)
                assert ('%zmm' in code) == (width == 512)
                assert ('%ymm' in code) == (width == 256)
                assert ('%k2' in code) == (width == 512)
                assert ('vzeroupper' in code) == (width >= 256)
                assert ('pmovmskb' in code) == (width in (128, 256))
                assert ('tzcnt' in code) == (bool(width) and 'bmi' in mask)
            if lib:
                count += verify(lib)
        for expr in ('__builtin_memchr(1,2,3)', '__builtin_memcmp("a",2,1)', '__builtin_memchr("a",1.,1)'):
            failed = execute(path, tool, '--check', '-e', f'int main(){{(void){expr};}}', status=1)
            assert b'byte search requires' in failed.stderr
    print(f'Search and comparison passed {count} checks up to protected pages')


if __name__ == '__main__':
    main()
