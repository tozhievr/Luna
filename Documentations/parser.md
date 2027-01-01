# Синтаксический анализ в recode

Парсер написан на C++29 и использует [лексер](lexer.md), [диагностику](diagnostics.md) и [библиотеку recode](stdlib.md). Он собирается отдельно. Действующий компилятор и cpp-ls продолжают использовать свои реализации.

Из корня `lunacpp-recode` выполните

```sh
python3 -m Tools.build --target parse --test
python3 -m Tools.parser_tables --check
```

## Разбор текста целиком

```cpp
import Parser.Parser;

using namespace luna;
using namespace luna::parse;

Column columns[64];
State states[2048];
Alternative edges[2048];

auto main() -> int
{
    Storage storage{};
    storage.Bind(columns, states, edges);
    lex::Options opts{};
    auto result = ParseSource(text("int f(){return 42;}"), storage, opts);
    return result.Accepted() ? 0 : 1;
}
```

Для файла `example.cpp` с этим кодом после сборки модулей выполните

```sh
../nextos/out/luna-nextos/lunac --target=linux --std=29 --stdlib=none \
  -fmodule-file=Parser.Parser=build/cpp29/Modules/Parser.Parser.bmi \
  example.cpp -o build/example
./build/example
```

По умолчанию `ParseSource` ожидает единицу трансляции. Четвёртый аргумент задаёт начальный символ, например `tables::expression`, `tables::statement`, `tables::declaration` или `Find(text("type-name"))`. Пятый задаёт лимит шагов. Профиль входного языка задаётся через `lex::Options`, включая `cpp29` и флаги расширений.

`Storage` заимствует массивы через `slice`. В примере они глобальные, чтобы избежать больших локальных массивов и разворачивания их инициализации компилятором. Для одновременных разборов нужны отдельные буферы. `Result::forest` действителен до повторного использования этих массивов. Диапазоны задаются в байтах исходного текста с исключённой правой границей.

При нехватке места или шагов результат содержит `Status::Limit`. Поле `resource` указывает, что исчерпано — позиции, состояния, альтернативы или шаги. Для настройки размеров используйте `stats`. Синтаксические и лексические ошибки различаются по `status`. Вызов `Diagnose(result, source, file, language, broker, scratch, sink)` из `Parser.Diagnostics` отправляет сообщение через брокер. Предложение вставить пропущенную точку с запятой требует проверки пользователем.

## Потоковый разбор

* Если токены уже доступны, создайте `Chart chart(storage, opts)` из `Parser.Chart`, вызовите `Reset(root)` и передавайте `Push(token, source)` до конца файла. Для физических позиций включите `preserve_trivia` у лексера. Методы `Accepts()` и `Expects(symbol)` проверяют текущую позицию.
* Для крупных файлов используйте `ParseUnits(source, storage, opts, receiver)` из `Parser.Units`. Буферы переиспользуются между объявлениями. Метод `receiver.GetRegion(Region, Range, const Forest&)` получает объявление, открытие или закрытие пространства имён. Метод `receiver.GetIssue(const Result&)` получает ошибку. Обрабатывайте лес внутри вызова. Для дальнейшего использования скопируйте нужные данные.
* После синтаксической ошибки парсер пытается продолжить со следующего объявления по точке с запятой или закрывающей скобке. Проверяйте `errors` и `status`. Поля `peak_states` и `peak_edges` показывают максимальный расход на регион. Одно большое объявление должно помещаться целиком. Пример приведён в [units.cpp](../Tests/Parse/units.cpp).

## Неоднозначность

Алгоритм Эрли хранит общие части разборов в `Parser.Forest`. Например, для `>>` он может рассмотреть сдвиг и две закрывающие угловые скобки. Принятие строки грамматикой ещё не подтверждает её семантическую корректность.

Модуль `Parser.Conditions` предоставляет `Solver`. Передайте в `bind` два массива `Index` и один массив `unsigned`, каждый длиной хотя бы `forest.states.size()`. Для `Resolve(forest, facts)` функция `facts(Predicate, Range)` сообщает, известно ли требуемое свойство имени или конструкции. Допустимы `Unknown`, `Proven`, `Refuted` и `Conflict`. Поиск имён остаётся задачей потребителя.

При `Ambiguous` поле `node` указывает на место выбора. Для явного выбора привяжите через `solver.selections.bind(picks)` массив `Selection` с индексами узлов и альтернатив этого леса. При `Pending` требуется уточнить факты. Только для `Unique` вызывайте `Visit(forest, decision, solver.work, visitor)` из `Parser.Tree`. Обход вызывает `enter`, `token` и `leave` без рекурсивных вызовов. Выбор действителен до следующего использования буферов решателя. См. [conditions.cpp](../Tests/Parse/conditions.cpp).

## Грамматика и проверка

Исходные данные — [cpp.bnf](../Library/Parser/cpp.bnf) и [nodes.tsv](../Library/Parser/nodes.tsv). Генератор `python3 -m Tools.parser_tables` раскрывает повторения и необязательные части, строит индексы и записывает `Parser.Tables`. Сопоставление терминалов находится в `Parser.Grammar`. Покрытие C++26 и C++29 ограничено перенесённой грамматикой и возможностями лексера.

Команда `python3 -m Tools.check_parser` собирает контрольный вариант системным компилятором C++23. Для независимого сравнения с парсером из `Host` сначала выполните `python3 Tools/language_server.py build`, затем `python3 -m Tools.check_parser --reference-build build/language-server`. Проверка охватывает потоковый режим на исходниках и тестах recode. На отдельных примерах и файлах до 20 000 байт она сравнивает результат, позицию остановки и множество достижимых правил с диапазонами, видами узлов и предикатами. Входной буфер проверочной программы ограничен 1 МиБ.
