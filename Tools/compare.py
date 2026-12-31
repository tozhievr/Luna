"""Report all measured pairs without averaging or selecting a preferred trial."""
import argparse
import csv
from fractions import Fraction
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def classify(a, b, percent):
    """Return 0 for Luna, 1 for a tie, 2 for Clang. Compare integers exactly."""
    if 100 * abs(a - b) <= percent * min(a, b):
        return 1
    return 0 if a < b else 2


def tally(pairs, percent):
    counts = [0, 0, 0]
    for a, b, _ in pairs:
        counts[classify(a, b, percent)] += 1
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tolerance', type=Fraction, default=Fraction(3), metavar='PERCENT',
                        help='Relative timing tolerance in percent (default 3)')
    parser.add_argument('--input', type=Path, default=ROOT / 'build/bench/results.csv')
    args = parser.parse_args()
    if args.tolerance < 0:
        parser.error('Tolerance must be nonnegative')
    groups = defaultdict(list)
    with args.input.open() as stream:
        for row in csv.DictReader(stream):
            key = row['case'], int(row['level']), row['metric']
            groups[key].append((int(row['Luna']), int(row['Clang']), int(row['units'])))
    cases = sorted({case for case, _, _ in groups})
    assert len(cases) == 13
    print('''# Luna Native и Clang 24 по отдельным замерам

Linux x86-64, Intel Core i5-11260H, CPU 4, 31 декабря 2026. Clang 24.0.0git d4b170a9d.
Оба компилятора получают один исходник из stdin и пишут ELF64 в stdout. Время компиляции включает запуск процесса и вывод объекта. Линковка измерению не подлежит.
Оба объекта связаны с одним тестовым приложением без LTO. Перед замерами сверяются 4096 входов с Clang -O0.
В каждой паре одно число итераций. Порядок вызовов чередуется. Скалярные функции вызываются с зависимостью по результату, массивы содержат 4096 элементов.
Тактовая частота и соседний поток SMT не изолированы.

''')
    print(f'Порог близости времени — **{float(args.tolerance):g}%**. '
          'Разницу делим на меньшее из двух времён. Если она не превышает порог, засчитываем ничью. '
          'Правило симметрично. Это практический допуск, который сам по себе не устанавливает причину расхождения.\n')
    print('Тройки в таблицах времени показывают **победы Luna / ничьи / победы Clang**. '
          'Жирным отмечены только победы Luna во всех повторах. Ничья победой не считается.\n')
    for metric, title, count in [('run', 'Исполнение', 33), ('compile', 'Компиляция', 7), ('text', 'Размер .text', 1)]:
        print(f'## {title}\n')
        print('Байты Luna / Clang.\n' if count == 1 else f'В каждой ячейке по {count} парных замеров.\n')
        print('| Тест | O0 | O1 | O2 | O3 |\n|:---|---:|---:|---:|---:|')
        full = [0] * 4
        for case in cases:
            cells = []
            for level in range(4):
                pairs = groups[case, level, metric]
                assert len(pairs) == count
                wins, ties, losses = tally(pairs, 0 if metric == 'text' else args.tolerance)
                label = f'{pairs[0][0]} / {pairs[0][1]}' if count == 1 else f'{wins} / {ties} / {losses}'
                if wins == count:
                    full[level] += 1
                    label = '**' + label + '**'
                cells.append(label)
            print('|', case, '|', ' | '.join(cells), '|')
        print('| Полные победы |', ' | '.join(f'{n}/13' for n in full), '|')
        print(f'\nСтрогих побед по всем режимам — {sum(full)} из 52.\n')
        total = tally([pair for key, pairs in groups.items() if key[2] == metric for pair in pairs],
                      0 if metric == 'text' else args.tolerance)
        print(f'Все пары — Luna {total[0]}, ничьи {total[1]}, Clang {total[2]}.\n')
    print('## Влияние допуска на время исполнения\n')
    print('| Допуск | Победы Luna | Ничьи | Победы Clang | Сочетания без поражений Luna |')
    print('|---:|---:|---:|---:|---:|')
    runs = [pairs for key, pairs in groups.items() if key[2] == 'run']
    for threshold in sorted({0, 1, 3, 5, args.tolerance}):
        counts = [tally(pairs, threshold) for pairs in runs]
        a, b, c = map(sum, zip(*counts))
        clean = sum(losses == 0 for _, _, losses in counts)
        print(f'| {float(threshold):g}% | {a} | {b} | {c} | {clean}/52 |')
    print()
    print('''## Как проверить

[CSV со всеми парами](../Benchmarks/results.csv) содержит времена в наносекундах, а для text указаны байты. Для run разделите время на units, чтобы получить время вызова или обработки элемента. Каждая строка сохраняет оба результата. Для времени проигрыш Luna означает Luna > Clang × (1 + допуск / 100). Размер кода сравнивается точно, без допуска.

Повторный запуск из корня проекта

```sh
python3 -m Tools.host
python3 -m Tools.check_leaf
python3 -m Tools.benchmark
python3 -m Tools.compare
```

Список задач использовался при разработке оптимизаций. Он не даёт гарантии на другом коде, при других размерах массивов или на других процессорах. Разница в единичных замерах может зависеть от планировщика и частоты CPU.''')

if __name__ == '__main__':
    main()
