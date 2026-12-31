"""Check the bounded code subset and the fail-closed Linux timing worker."""
import os
import resource
import signal

from . import modules
from .check_skarn import require
from .config import WORKROOT
from .skarn_cli import invoke
from .skarn_lab import isolate, measure


def check_ordered():
    # A stride of 2^60 keeps the complete image small enough to enumerate.
    stride = 1 << 60
    mask = (1 << 64) - 1
    for pred in ('ult', 'ugt', 'slt', 'sgt'):
        sign = (1 << 63) if pred[0] == 's' else 0

        def taken(x, y):
            a = ((stride * x + 5) & mask) ^ sign
            b = ((other * y + offset) & mask) ^ sign
            return a < b if pred.endswith('lt') else a > b

        for other, offset in [(0, 0), (0, mask), (0, 1 << 63), (0, (1 << 63) + 5),
                              (2*stride, 7), (1 << 63, 5)]:
            source = f'''fn @bounds(%x:i64,%y:i64)->i64{{
              ^b: br (icmp.{pred} (add (mul %x,(iconst.i64 {stride})),(iconst.i64 5)),
                                 (add (mul %y,(iconst.i64 {other})),(iconst.i64 {offset}))),^t,^f
              ^t: ret %x
              ^f: ret %y
            }}'''.encode()
            possible = {taken(x, y) for x in range(16) for y in range(16)}
            lines = invoke('q', source).splitlines()
            require(len(lines) == 2, lines)
            for required, line in zip((True, False), lines):
                _, status, *args = line.split()
                if required in possible:
                    require(status == b'sat' and taken(*map(int, args)) == required, (source, line))
                else:
                    require(status == b'unsat', (source, line))
    same = b'fn @same(%x:i64)->i64{^b:br (icmp.ult %x,%x),^t,^f ^t:ret %x ^f:ret %x}'
    require(invoke('q', same).startswith(b'true unknown'), 'correlated extrema')


def check():
    modules.build(target='skarn')
    check_ordered()
    fixtures = WORKROOT / 'Tests/skarn'
    rejected = [(fixtures / name).read_bytes() for name in ('calls.skn', 'swap.skn', 'before.skn', 'sum.skn')]
    rejected.extend([
        b'fn @bad(%x:i64,%y:i64)->i64{^b:ret (udiv %x,%y)}',
        b'fn @bad(%x:i64,%y:i64)->i64{^b:ret (shl %x,(iconst.i64 64))}',
        b'fn @bad(%x:i64,%y:i64)->i64{^b:ret (add.nsw %x,%y)}',
        b'fn @bad(%x:secret i64,%y:i64)->i64{^b:ret %x}',
    ])
    for source in rejected:
        try:
            invoke('l', source, 3)
        except RuntimeError:
            pass
        else:
            raise AssertionError(source)
    # No untrusted code in this probe. A forbidden, harmless syscall must
    # terminate the process rather than falling back to unrestricted execution.
    pid = os.fork()
    if not pid:
        resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
        guard = isolate()
        os.getpid()
        os._exit(1)
    _, status = os.waitpid(pid, 0)
    require(os.waitstatus_to_exitcode(status) == -signal.SIGSYS, 'seccomp filter inactive')
    for name, mode, paths in [('paths', 'throughput', 2), ('pressure', 'latency', 1)]:
        result = measure((fixtures / (name + '.skn')).read_bytes(), mode=mode, trials=7)
        require(result['paths'] == paths and len(result['batches_ns']) == 7, result)
        require(all(a > 0 and b > 0 for a, b in result['batches_ns']), result)
    print('48 ordered outcomes, Block Lab isolation, 8 rejected regions and 14 paired timings passed')


if __name__ == '__main__':
    check()
