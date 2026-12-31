"""Run only the fixed, trusted Skarn fixtures on the local x86-64 host."""
import ctypes as c
import mmap
from pathlib import Path
import random
import re
from tempfile import TemporaryDirectory

from . import modules
from .check_skarn import MASK, native, require
from .config import WORKROOT
from .skarn_cli import invoke

SOURCE = (WORKROOT / 'Tests/skarn/sum.skn').read_bytes()


def features():
    with open('/proc/cpuinfo') as stream:
        return set(next(line for line in stream if line.startswith('flags')).split())


def reductions(root, flags):
    rng = random.Random(11260)
    count = 0
    # End each array at a guard page. Reading one element too many also
    # fails when the spurious value would not change the numerical result.
    page = mmap.PAGESIZE
    protect = c.CDLL(None).mprotect
    protect.argtypes = (c.c_void_p, c.c_size_t, c.c_int)
    with mmap.mmap(-1, page * 2) as region:
        end = c.addressof(c.c_char.from_buffer(region)) + page
        require(protect(end, page, 0) == 0, 'guard page')
        for level, reg in [(3, b'ymm0'), (4, b'zmm0')]:
            for seed in [0, 17]:
                source = SOURCE.replace(b'@sum', b'@reduce')
                if seed:
                    source = source.replace(b'^loop(%z, %z), ^exit(%z)', b'^loop(%z, %base), ^exit(%base)')
                    source = source.replace(b'^entry:', b'^entry: %base = iconst.i64 17')
                asm = invoke('s', source, 3, cpu='TGL', isa=level)
                require(b'vpaddq ' + reg in asm and b'vzeroupper' in asm, (level, seed))
                dest = root / f'reduction-{level}-{seed}'
                dest.mkdir()
                fn = native(dest, 'reduce', asm, (c.c_void_p, c.c_int64))
                if 'avx2' not in flags or (level == 4 and 'avx512f' not in flags):
                    continue
                for n in [-13, *range(0, 193), 255, 256, 257, 511, 512]:
                    values = [rng.getrandbits(64) for _ in range(max(n, 0))]
                    address = end - 8 * len(values)
                    array = (c.c_uint64 * len(values)).from_address(address)
                    array[:] = values
                    expected = (seed + sum(values)) & MASK
                    require(fn(address, n) == expected, (level, seed, n))
                    if n in (0, 1, 31, 32, 33, 63, 64, 65, 511):
                        require(int(invoke('r', source, args=(0, n), memory=values)) == expected, n)
                    count += 1
    return count


def check():
    modules.build(True, target='skarn')
    flags = features()
    cpus = re.findall(r'return text\("([^"]+)"\)', (WORKROOT / 'Sources/Skarn/Uops.ixx').read_text())
    for cpu in cpus:
        report = invoke('e', SOURCE, 3, cpu=cpu)
        require(report.startswith(f'cpu {cpu}\n'.encode()), cpu)
        require(b'vpaddq' not in invoke('s', SOURCE, 3, cpu=cpu), 'tuning changed ISA')
    for old, new in [(b'%i, 8', b'%i, 16'), (b'add %acc', b'sub %acc'),
                     (b'icmp.slt', b'icmp.ult'), (b'%i, (iconst.i64 1)', b'%i, (iconst.i64 2)'),
                     (b'%x    = load', b'%extra = load.i64 %m0, %a %x = load')]:
        altered = SOURCE.replace(old, new)
        require(altered != SOURCE and b'vpaddq' not in invoke('s', altered, 3, isa=4), old)
    require(b'vpaddq' not in invoke('S', SOURCE, 3, (0, 1), (1,), isa=3), 'short training')
    require(b'vpaddq' in invoke('S', SOURCE, 3, (0, 128), [1]*128, isa=3), 'long training')
    with TemporaryDirectory() as tmp:
        root = Path(tmp)
        results = reductions(root, flags)
        shifts = 0
        for op, ins in [('shl', 'shlx'), ('lshr', 'shrx'), ('ashr', 'sarx')]:
            code = f'fn @shift(%x:i64,%y:i64)->i64{{^b:ret ({op} %x,%y)}}'.encode()
            asm = invoke('s', code, 2, cpu='SKL', isa=3)
            require(ins.encode() in asm and ins.encode() not in invoke('s', code, 2, cpu='SKL'), op)
            folder = root / op
            folder.mkdir()
            fn = native(folder, 'shift', asm, (c.c_uint64, c.c_uint64))
            if 'bmi2' in flags:
                for x in (0, 1, 12345678, 1 << 63, MASK):
                    for y in range(64):
                        result = {'shl': x << y, 'lshr': x >> y, 'ashr': c.c_int64(x).value >> y}[op]
                        require(fn(x, y) == result & MASK, (op, x, y))
                        shifts += 1
    print(f'{len(cpus)-1} CPU profiles + generic, {results} bounded SIMD sums, {shifts} BMI2 shifts')


if __name__ == '__main__':
    check()
