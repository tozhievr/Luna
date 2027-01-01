<p align="center">
  <img src="assets/logo.svg" alt="Luna Labs" width="320"/>
</p>

<p align="center">
  <img alt="Версия 1.0.3" src="https://img.shields.io/badge/version-1.0.3-6C5CE7"/>
  <img alt="Лицензия MIT" src="https://img.shields.io/badge/license-MIT-2ECC71"/>
  <img alt="Linux x86-64" src="https://img.shields.io/badge/Linux-x86--64-FCC624?logo=linux&logoColor=black"/>
  <img alt="Windows x86-64" src="https://img.shields.io/badge/Windows-x86--64-0078D4?logo=windows&logoColor=white"/>
  <img alt="macOS x86-64" src="https://img.shields.io/badge/macOS-x86--64-000000?logo=apple&logoColor=white"/>
  <img alt="Самосборка" src="https://img.shields.io/badge/self--hosted-yes-8B7CFF"/>
  <img alt="Документация EN RU" src="https://img.shields.io/badge/docs-EN%20%7C%20RU-4C3BCF"/>
  <img alt="C++26 и C++29" src="https://img.shields.io/badge/C%2B%2B-26%20%2F%2029-6C5CE7"/>
</p>

<p align="center">
  <a href="README.md">English</a>
  ·
  <a href="Documentations/ru/index.md">Документация</a>
  ·
  <a href="Documentations/ru/language.md">Язык</a>
  ·
  <a href="Documentations/ru/benchmarks.md">Замеры</a>
  ·
  <a href="Documentations/ru/use-cases.md">Сценарии</a>
</p>

# Luna

**Luna работает без препроцессора.** Зависимости подключаются по имени модуля через `import` и `export import`. Например, для `std::size_t` доступен модуль `std.scalar`. Директивы, макросы и включение заголовков в язык не входят.

Luna — самостоятельный проект компилятора организации **Luna Labs**. Native Luna переводит современный C++ — **C++26** и черновик **C++29** — в статические образы x86-64 для Linux, Windows, macOS и NextOS. После первой сборки Luna пересобирает себя из исходников и SDK без libc, внешнего ассемблера и компоновщика.

Luna — язык только современного C++. Модули, концепты, вычисления при компиляции и поверхность C++26/29 составляют контракт. Более ранние диалекты от C++98 до C++23 лежат вне этого контракта. Покрытие выпускаемого Native и более широких выборок recode описано в [Documentations/ru/language.md](Documentations/ru/language.md).

Текущая версия указана в [VERSION](VERSION). Проверить установленный компилятор можно командой `luna --version`.

## Главное

- Самособираемый драйвер Native для Linux ELF64, Windows PE32+ и macOS Mach-O
- [Модули и LBMI](Documentations/ru/modules.md) — `luna --emit=bmi`, `--check`, `--emit=obj`
- Современный C++26/29: модули, шаблоны, концепты, классы, `constexpr`
- Отдельные реализации модулей и `export import`
- [Типизированный ввод и вывод](Documentations/ru/language.md#ввод-и-вывод) через `import std.text;`
- [Выбор инструкций x86-64](Documentations/ru/language.md#инструкции-процессора) через `luna -O3 --print-target-features`
- PAL стандартной библиотеки для Windows, Linux, macOS и NextOS
- Кросс-сборка с Linux через `--target=windows`, `--target=macos` и `--target=nextos`
- Замеры Native x86-64 рядом с Clang

## Быстрый старт

Linux x86-64. Хостовый компилятор C++23 нужен только для первого посева:

```sh
python3 Tools/host.py
build/luna --version
build/luna -I SDK/Linux Examples/Linux/Main.cpp -o build/example
build/example
```

Ожидается `Sum = 42`.

Пересборка компилятора самим собой:

```sh
sh Tools/selfhost.sh
```

Кросс-сборка с Linux:

```sh
build/luna --target=windows -I SDK/Windows Examples/Windows/Main.cpp -o build/example.exe
build/luna --target=macos -I SDK/MacOS Examples/MacOS/Main.cpp -o build/example.macho
build/luna --target=nextos --vela-package=dev.example.sum -e 'int main(){return 42;}' -o build/Sum.vela
```

В полном репозитории команда `python3 -m Tools.build --target nextos --test` собирает оба образа Vela и выполняет их в симуляторе NextOS. Подробности приведены в [руководстве по Linux](Documentations/Linux.md).

Пакеты Windows и macOS содержат свой `luna`, который собирает `Sources/Driver/Windows` или `Sources/Driver/MacOS`.

Linux-выпуск также содержит Luna LS и расширение VS Code:

```sh
python3 Tools/package_ide.py
```

## Документация

| Тема | English | Русский |
|---|---|---|
| Обзор | [Documentations/en](Documentations/en/index.md) | [Documentations/ru](Documentations/ru/index.md) |
| Язык и стандарты | [language](Documentations/en/language.md) | [язык](Documentations/ru/language.md) |
| Платформы и PAL | [platforms](Documentations/en/platforms.md) | [платформы](Documentations/ru/platforms.md) |
| Сценарии | [use cases](Documentations/en/use-cases.md) | [сценарии](Documentations/ru/use-cases.md) |
| Замеры | [benchmarks](Documentations/en/benchmarks.md) | [замеры](Documentations/ru/benchmarks.md) |
| Самосборка и CI | [self-host](Documentations/en/selfhost.md) | [самосборка](Documentations/ru/selfhost.md) |
| Языковой сервер и VS Code | [language server](Documentations/en/language-server.md) | [языковой сервер](Documentations/ru/language-server.md) |

Подробности Native, SEAL, Skarn и исторического дерева recode остаются в [`Documentations/`](Documentations/README.md).

## Состав репозитория

| Путь | Назначение |
|---|---|
| `Sources/Native` | Генератор x86-64, запись PE и Mach-O |
| `Sources/Driver/Linux` | Самособираемый драйвер Linux и `--target` |
| `Sources/Driver/Windows` | Драйвер Windows и среда kernel32 |
| `Sources/Driver/MacOS` | Драйвер Darwin и PAL системных вызовов |
| `SDK/Luna/pal` | Платформенный слой стандартной библиотеки |
| `SDK/Linux`, `SDK/Windows`, `SDK/MacOS` | Модули ввода-вывода Native |
| `Examples` | Короткие программы для каждой цели Native |
| `Tools` | Посев, самосборка, проверки, тег выпуска |
| `Cppls`, `Host` | Языковой сервер Luna LS и хостовый фронтенд анализа |
| `vscode` | Расширение VS Code для Luna LS |
| `.github/workflows` | CI, самосборка и GitHub Releases |

## Лицензия

MIT. См. [LICENSE](LICENSE).
