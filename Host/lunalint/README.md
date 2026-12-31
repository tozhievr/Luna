# LunaLint (RFC-0001)

Линтер C++26/29 на общем фронтенде LunaC++. Реализация RFC-0001 «LunaLint для C++26 и C++29 на общем фронтенде LunaC++»: библиотека анализа, CLI `lunalint`, встраивание в компилятор (`lunac --lint`) и в языковой сервер (`lunac_lsp`).

LunaLint не содержит собственного лексера и парсера. Единицу читает обычная сессия Luna Frontend (lossless-лексер → `GeneralizedParser` → `sema::Session`, как в драйвере `lunac`), кодогенерации нет. Карта зависимостей взята из `project_index` (`frontend-lexer`, `frontend-parser`, `frontend-sema`, цели Gelly `lunacpp_lexer/ast/parser/sema/driver`).

> Прежний линтер (`tools/lunalint` с DLL-паками и `plugins/lint/lunac_lint.dll`, правила `LNT-001…008`) удалён: его заменяет эта библиотека. Из Gelly убраны задачи `lunac_lint_dll` и `lunalint_*_dll`, из установщика — соответствующие DLL.

## Раскладка (RFC §20.1)

| Путь | Назначение |
| --- | --- |
| `modules/lint/lunalint.core.cppm` | контракт чтения (`UnitView`, `SyntaxIndex`, `ProjectFacts`), `Rule`, `RuleDescriptor`, `Candidate`, `Gap`, покрытие, `Answer<T>` |
| `src/text/` | JSON, подмножество TOML, UTF-8, `scalar-tabs`, SHA-256, glob |
| `src/frontend_view/` | **единственный** модуль, знающий внутренности LunaC++: `ProgramSession` (CLI), `DeclReader`/`TokenRecorder` (хосты со своей сессией) |
| `src/rules/` | `lunalint.rules.cppm` — стиль; `lunalint.rules.syntax.cppm` — R01–R07 |
| `src/config/` | манифест сборки v1, `lint.toml` (с `[models]`), разрешение настроек (§14.3) |
| `src/report/` | отпечатки, подавления, базовая линия, JSON v1, текст, каталог сообщений |
| `src/edits/` | применение правок, конфликты, эквивалентность токенов, diff, защищённая запись |
| `src/engine/` | запуск программ, слияние вариантов, программные правила, политика, коды выхода, исправления, `lint_views`/`flatten` для встраивания |
| `apps/lunalint/` | CLI |
| `tests/` | 191 проверка на реальном фронтенде |
| `examples/` | манифест, `lint.toml`, исходники |

## Правила

| Правило | Что делает | Опора |
| --- | --- | --- |
| `style.trailing-space` (R08) | хвостовые пробелы, автоисправление `automatic` | токены |
| `style.line-length` | ширина `scalar-tabs`, предел включительно | байты |
| `style.brace-line` | открывающая/закрывающая скобка первой на строке | токены |
| `style.uppercase-id`, `style.id-length` | имена из `sema::Scopes` + узлы `DeclaratorId` (параметры, локальные) | Sema + дерево |
| `life.expired-view` (R01) | сводка «функция возвращает представление локального владельца при условии» + чтение в вызывающем, условие подставляется из аргумента (`local == true`), цепочка `life_begin → borrow → life_end_on_return → propagation → read` | дерево + модели `view_types`/`owner_types` |
| `coro.lock-across-suspend` (R02) | блокировка из `lock_types`, не снятая (`unlock()`/конец блока) до `co_await`/`co_yield`; `defer_lock` не считается, `suspend_never` пропускается | дерево + модель |
| `contract.observable-effect` (R03) | присваивание, `++/--`, вызов с эффектом в предикате `pre/post/contract_assert`; неизвестный вызов даёт пробел, не диагноз | дерево + `[models]` |
| `flow.unsequenced-write` (R04) | запись и обращение к одному скаляру в операндах `+ - * / % < == & \| ^ <=> .*` (не `<<`, `&&`, `,`, `?:`, не аргументы вызова) | дерево |
| `project.odr-divergence` (R05) | `inline`-функции с внешней связью в разных единицах **одной** программы: сравнение лексем, первая разница с двумя позициями; без манифеста — `missing-link-set` | токены + манифест |
| `port.template-pack-index` (R06) | `factories...[0]<int>` в `cpp29`, если `portable_to` содержит `cpp26` | дерево |
| `init.invalid-read` (R07) | чтение автоматического скаляра без инициализатора (erroneous behavior C++26), `unsigned char`/`[[indeterminate]]`/`static` исключены; управление потоком — честный пробел | дерево |

Каждое правило обязано сказать, чего оно не видело: нет скелета синтаксиса, неизвестный вызов, неоднозначная перегрузка — это `gap` (`recovery`, `missing-profile`, `unknown-return-origin`, …) и статус `partial`, а не «чисто».

## Интеграция

- **Компилятор.** `lunac --lint [--lint-config=lint.toml]` запускает LunaLint в той же сессии: токены пишутся `TokenRecorder` в том же проходе, что кормит парсер, имена и скелет читаются из тех же `CompilationGraph`/`sema::Session`. Второго разбора нет. Если компиляция остановилась на ошибке, текстовые правила всё равно работают (токены восстанавливаются лексером), семантические — дают пробел. `lint.toml` ищется вверх от первого входного файла; без него действуют профили `correctness` и `lowercase-32`.
- **Языковой сервер.** `lunac_lsp` включает линтер флагом `enable_lint` (`--no-lint` отключает, `workspace/didChangeConfiguration` → `lunac.lint`). Диагностики приходят из того же прогона компилятора, что и ошибки языка, источник `lunac-lint`, код — идентификатор правила; `textDocument/codeAction` отдаёт `quickfix` «Удалить хвостовые пробелы» / «Remove trailing whitespace». При изменении документа сервер обновляет диагностику и привязывает правки к текущей версии. Диапазоны переводятся из байтов в согласованную с клиентом кодировку. `lint.toml` берётся из корня рабочей области.
- **Менеджер пакетов.** `lpm lint` вызывает соседний `lunalint.exe check --auto-project`. При наличии `build/lint.json` параметры `--format json` и `--file src/main.cpp` сохраняют проектный режим. Позиционные файлы без `--project` проверяются в текстовом режиме. Явный `--project` имеет приоритет.

## Ограничения

- Скелет синтаксиса строится только из того, что фронтенд закоммитил. Если Sema остановилась (неразрешимое имя, например `std::string_view` без интерфейса стандартной библиотеки Luna, где есть только `luna::string_view`), структурные правила дают пробел `recovery`. RFC §02 на настоящем `std::string_view` поэтому не воспроизводится; тот же пример с локальным типом `string_view` проверен тестом.
- Идентичность объектов в R01/R04/R07 — по написанному имени в пределах одной функции (допущение записано в `assumptions`). Параметры шаблонов, метки, захваты лямбд и структурированные привязки в правилах имён не покрыты.
- Профиль языка сессии (`cpp26`/`cpp29`) берётся по умолчанию из фронтенда; `dialect` манифеста пока только метка отчёта и вход правила R06.
- Таблица `Lu/Lt` — компактный профиль `luna-lu-lt-1`.
- Кэш запросов (§8), планировщик и изоляция процессов (§18), внешний протокол правил (§12.3) не реализованы: запуск последовательный.

## Сборка и запуск

```powershell
$env:GELLY_STD_MODULE = 'C:\Program Files\Microsoft Visual Studio\18\Community\VC\Tools\MSVC\14.52.37025\modules\std.ixx'
cd D:\lunacpp
gelly build lunalint lunalint_tests lunac lunac_lsp lpm light_plugins_and_lsp_test
.\.build\gelly\bin\lunalint_tests.exe

.\.build\gelly\bin\lunalint.exe check --project lunalint\examples\build\lint.json
.\.build\gelly\bin\lunalint.exe check --project lunalint\examples\build\lint.json --format json
.\.build\gelly\bin\lunalint.exe rules
.\.build\gelly\bin\lunalint.exe dump-syntax lunalint\examples\src\flow.cpp
.\.build\gelly\bin\lunac.exe --check --lint lunalint\examples\src\style.cpp
```

Без `--project` работают только текстовые правила (лексер без семантики).
