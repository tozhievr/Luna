"""Check emitted bytes and pairwise regressions against a saved compiler."""
from collections import defaultdict
import csv
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

from .compare import tally

ROOT = Path(__file__).resolve().parents[1]


def read(name):
    runs = defaultdict(list)
    sizes = {}
    with (ROOT / 'Benchmarks' / name).open() as stream:
        for row in csv.DictReader(stream):
            key = row['case'], int(row['level'])
            if row['metric'] == 'run':
                runs[key].append(tuple(int(row[k]) for k in ('Luna', 'Clang', 'units')))
            elif row['metric'] == 'text':
                sizes[key] = int(row['Luna'])
    if set(sizes) != set(runs) or any(len(group) != 33 for group in runs.values()):
        raise ValueError(name)
    return {key: tally(group, 3) for key, group in runs.items()}, sizes


def code(directory, binary, case, level):
    path = ROOT / 'Benchmarks/cases' / (case + '.cpp')
    data = subprocess.check_output([binary, f'-O{level}'], input=b'extern "C" ' + path.read_bytes())
    obj = directory / 'case.o'
    raw = directory / 'case.bin'
    obj.write_bytes(data)
    subprocess.run(['objcopy', '-O', 'binary', '-j', '.text', obj, raw], check=True)
    return raw.read_bytes()


def main():
    before, old_sizes = read('baseline.csv')
    after, sizes = read('results.csv')
    assert len(before) == 52 and before.keys() == after.keys()
    print('''# Изменения в Native

В таблице показаны только сочетания с изменившимся машинным кодом Luna.
Числа в последних двух столбцах показывают, в скольких из 33 пар Luna уступила Clang более чем на 3%.
Данные взяты из [старого](../Benchmarks/baseline.csv) и [нового](../Benchmarks/results.csv) прогонов.

| Тест | Режим | .text до, Б | .text после, Б | Поражения до | Поражения после |
|:---|---:|---:|---:|---:|---:|''')
    changed = []
    with TemporaryDirectory() as name:
        for key in sorted(before):
            case, level = key
            a = code(Path(name), ROOT / 'build/prior/luna', case, level)
            b = code(Path(name), ROOT / 'build/luna', case, level)
            assert len(a) == old_sizes[key] and len(b) == sizes[key]
            if a != b:
                changed.append(key)
                print(f'| {case} | O{level} | {len(a)} | {len(b)} | {before[key][2]} | {after[key][2]} |')
    for title, keys in [('Изменившийся код', changed), ('Прежний код', set(before) - set(changed))]:
        old = sum(before[k][2] == 0 for k in keys)
        new = sum(after[k][2] == 0 for k in keys)
        print(f'\n{title}. Без поражений до изменений {old}/{len(keys)}, после {new}/{len(keys)}.')
    print('''
## Контроль одинакового кода

Для каждой пары теста и уровня обе точки вызова связаны с одним адресом функции Luna. Адреса проверены через nm. Число итераций, порядок вызовов и порог 3% те же, что в основном тесте. Контроль запущен отдельно, его результаты не вычитаются из основных замеров.
''')
    control = defaultdict(list)
    with (ROOT / 'Benchmarks/control.csv').open() as stream:
        for row in csv.DictReader(stream):
            key = row['case'], int(row['level'])
            control[key].append(tuple(int(row[k]) for k in ('first_ns', 'second_ns', 'units')))
    assert control.keys() == after.keys() and all(len(group) == 33 for group in control.values())
    counts = [tally(group, 3) for group in control.values()]
    a, b, c = map(sum, zip(*counts))
    print(f'Из {a + b + c} пар первый вызов быстрее в {a}, второй в {c}, в пределах допуска {b}.')
    print(f'В {sum(t != 33 for _, t, _ in counts)} из 52 сочетаний одинаковый код хотя бы раз вышел за допуск.')
    print(f'При сохранении ролей первый участник остался без поражений в {sum(n == 0 for _, _, n in counts)} из 52.')
    print('Это характеризует разброс измерений. Причину конкретного проигрыша контроль не устанавливает.')
    print('\n[Все пары контроля](../Benchmarks/control.csv). Для повтора запустите python3 -m Tools.control после стандартного бенчмарка.')
    print('''
## Векторные расширения

Отдельные прогоны с одинаковым -march у обоих компиляторов. Тройки показывают победы Luna, ничьи и победы Clang при допуске 3%. Эти замеры не входят в основные 52 сочетания.

| Тест | Режим | x86-64 | [v3](../Benchmarks/x86-64-v3.csv) | [v4](../Benchmarks/x86-64-v4.csv) |
|:---|---:|---:|---:|---:|''')
    v3, _ = read('x86-64-v3.csv')
    v4, _ = read('x86-64-v4.csv')
    for key in sorted(v3):
        cells = [' / '.join(map(str, table[key])) for table in (after, v3, v4)]
        print(f'| {key[0]} | O{key[1]} | ' + ' | '.join(cells) + ' |')


if __name__ == '__main__':
    main()
