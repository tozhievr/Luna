"""Generate bounded SSA loops with live-through inputs and parallel copies."""
import argparse
import ctypes as c
import os
from pathlib import Path
from random import Random
from tempfile import TemporaryDirectory

from . import modules
from .check_skarn import MASK, native, require
from .skarn_cli import invoke


def generate(index, rng):
    name = f'cycle{index}'
    width = index % 7 + 1
    turns = rng.randrange(1, 13)
    constants = [rng.getrandbits(31) for _ in range(width - 1)]
    order = list(range(width))
    rng.shuffle(order)
    if index % 3 == 1:
        order = [rng.randrange(width) for _ in order]
    stride = rng.randrange(1, 32)
    initial = ['%x', *(f'(iconst.i64 {n})' for n in constants)]
    params = ','.join(f'%a{i}:i64' for i in range(width))
    source = [f'fn @{name}(%x:i64,%y:i64)->i64{{', '^entry:',
              f'jump ^body({",".join(initial)},(iconst.i64 {turns}))', f'^body({params},%n:i64):']
    for i in range(width):
        source.append(f'%b{i}=add (xor %a{i},%y),(iconst.i64 {stride+i})')
    source.append('%next=sub %n,(iconst.i64 1)')
    back = '^body(' + ','.join(f'%b{i}' for i in order) + ',%next)'
    result = '%b0'
    for i in range(1, width):
        result = f'(sub (mul {result},(iconst.i64 3)),%b{i})'
    done = f'^exit({result})'
    if index % 2:
        source.append(f'br (icmp.ne %next,(iconst.i64 0)),{back},{done}')
    else:
        source.append(f'br (icmp.eq %next,(iconst.i64 0)),{done},{back}')
    source.extend(['^exit(%r:i64):', 'ret (xor %r,%x)', '}'])

    def reference(x, y):
        state = [x, *constants]
        for _ in range(turns):
            values = [((a ^ y) + stride + i) & MASK for i, a in enumerate(state)]
            state = [values[i] for i in order]
        answer = values[0]
        for v in values[1:]:
            answer = (3 * answer - v) & MASK
        return answer ^ x

    return name, '\n'.join(source).encode(), reference


def check(seed, cases):
    if os.environ.get('LUNA_SKARN_NATIVE') != '1':
        modules.build(target='skarn')
    rng = Random(seed)
    executions = 0
    for i in range(cases):
        name, source, reference = generate(i, rng)
        pairs = [(0, 0), (MASK, 1), (1 << 63, MASK), (1, 1)]
        pairs.extend((rng.getrandbits(64), rng.getrandbits(64)) for _ in range(4))
        try:
            canonical = invoke('p', source)
            require(canonical == invoke('p', canonical), 'round trip')
            answers = [reference(x, y) for x, y in pairs]
            require([int(invoke('r', canonical, args=p)) for p in pairs] == answers, 'interpreter')
            for tier in (2, 3):
                for mode in ('s', 'o'):
                    with TemporaryDirectory() as tmp:
                        fn = native(Path(tmp), name, invoke(mode, source, tier), [c.c_uint64] * 2)
                        results = [fn(x, y) for x, y in pairs]
                        require(results == answers, (mode, tier, results, answers))
                        executions += len(results)
        except Exception:
            print(f'seed={seed}, case={i}\n{source.decode()}')
            raise
    print(f'{cases} generated loops, {executions} native executions matched, seed={seed}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seed', type=int, default=20261223)
    parser.add_argument('--cases', type=int, default=64)
    options = parser.parse_args()
    if not 1 <= options.cases <= 1024:
        parser.error('expected 1..1024 cases')
    check(options.seed, options.cases)
