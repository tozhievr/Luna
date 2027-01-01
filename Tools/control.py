"""A/A time comparison using two names for the same function address."""
import csv
import os

from .benchmark import ARRAYS, OUT, ROOT, run
from .compare import tally


def main():
    allowed = os.sched_getaffinity(0)
    os.sched_setaffinity(0, {4 if 4 in allowed else min(allowed)})
    summary = []
    with (OUT / 'control.csv').open('w') as stream:
        writer = csv.writer(stream)
        writer.writerow(['case', 'level', 'trial', 'first_ns', 'second_ns', 'units'])
        for path in sorted((ROOT / 'Benchmarks/Cases').glob('*.cpp')):
            case = path.stem
            for level in range(4):
                binary = OUT / f'{case}.O{level}'
                control = OUT / 'control'
                run('clang++', '-no-pie', '-Wl,-z,noexecstack', '-Wl,--defsym=Clang=Luna',
                    OUT / f'runner{int(case in ARRAYS)}.o', f'{binary}.Luna.o',
                    OUT / f'{case}.gold.o', '-o', control)
                names = {line.split()[-1]: line.split()[0] for line in run('nm', control).splitlines()}
                if names[b'Clang'] != names[b'Luna']:
                    raise ValueError(case)
                samples = [list(map(int, line.split())) for line in run(control).splitlines()]
                if len(samples) != 33:
                    raise ValueError(case)
                writer.writerows([case, level, i, *row] for i, row in enumerate(samples, 1))
                summary.append(tally(samples, 3))
    print('First faster, tied, second faster:', *map(sum, zip(*summary)))
    print('At least one difference over 3%:', sum(ties != 33 for _, ties, _ in summary))
    print('Second faster at least once:', sum(second > 0 for _, _, second in summary))


if __name__ == '__main__':
    main()
