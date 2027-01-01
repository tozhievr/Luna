# Языковой сервер и VS Code

Luna LS — языковой сервер для исходников Luna и модулей `SDK/Luna`. Он продолжает конструкцию cpp-ls и входит в этот репозиторий как `luna-ls` и `luna-ls-worker`.

Сервер говорит по LSP через стандартные потоки. Worker запускает хостовый фронтенд анализа из `Host/` в отдельном процессе, поэтому зависание или сбой проверки не роняет сессию редактора. Native Luna в `Sources/` остаётся самособираемым компилятором. Языковой сервер собирается Clang, CMake и libstdc++.

## Возможности

- Диагностика по запросу и публикация диагностик
- Hover, переход к определению, автодополнение с импортом, подсказки сигнатур
- Поиск ссылок, подготовка переименования и переименование
- Quick Fix (`Ctrl+.`) с повторной проверкой
- LunaLint по ближайшему `.cppls.toml` или `lint.toml`
- Координаты UTF-8 и UTF-16

Параметры проекта хранятся в `.luna-ls.toml`. Старый `.cpp-ls.toml` читается, если файла Luna нет.

```toml
[language]
standard = "c++29"

[server]
workers = "auto"
latencyProfile = "balanced"
```

## Сборка

Нужны Clang с модулями C++26, CMake 4.5, Ninja, LLD и libstdc++ 16:

```sh
python3 Tools/language_server.py build
python3 Tools/language_server.py test
```

Бинарники появляются в `build/language-server/luna-ls` и `build/language-server/luna-ls-worker`. Пару нужно обновлять вместе.

## VS Code

```sh
python3 Tools/package_ide.py
code --install-extension build/luna-ls-$(tr -d '\n' < VERSION)-linux-x64.vsix
```

CI собирает тот же VSIX. Linux-архив выпуска содержит `luna-ls`, `luna-ls-worker` и расширение.

Расширение ищет `SDK/Luna/std.ixx` в рабочей области, затем встроенную копию. Явный выбор задают `luna.stdlibPaths` или `LUNA_STDLIB`. Для локальной сборки укажите `luna.serverPath` и `luna.workerPath` либо оставьте их пустыми: расширение найдёт `build/language-server`.

| Настройка | По умолчанию | Смысл |
|---|---|---|
| `luna.serverPath` / `luna.workerPath` | пусто | Явные пути к серверу и worker |
| `luna.workers` | 0 | Число worker; 0 — авто |
| `luna.analysisBudgetMs` | 10000 | Бюджет диагностики; worker убивается на 3× |
| `luna.navigationBudgetMs` | 2000 | Hover, definition, completion, signature help |
| `luna.workspaceBudgetMs` | 8000 | References и rename |
| `luna.stdlibPaths` | `[]` | Индексируемые корни библиотеки; rename их не правит |
| `luna.language` | `auto` | Язык hover и отказов rename |

Команды: **Luna: Restart Language Server**, **Luna: Show Server Status**, **Luna: Show Output**, **Luna: Configure LunaLint (.cppls.toml)**.

## Проверка без VS Code

```sh
python3 Tests/Integration/cppls_stdlib.py \
  build/language-server/luna-ls \
  build/language-server/luna-ls-worker \
  SDK/Luna
cd vscode && npm test
```

Сессия stdlib открывает шесть модулей, вносит незакрытый комментарий в один буфер и проверяет, что сервер остаётся доступен. Крупные импорты могут дать `analysis.limited` и оставить лексическую навигацию. Полную семантику тяжёлого файла проверяйте компилятором.
