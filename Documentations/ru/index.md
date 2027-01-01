# Документация Luna

Luna Labs публикует Luna как самостоятельный компилятор. Native Luna читает исходники и модули C++, проверяет поддерживаемое подмножество, выпускает код x86-64 и записывает статический образ.

## С чего начать

1. [Сборка и запуск](../../README.ru.md)
2. [Язык, стандарты и покрытие](language.md)
3. [Платформы и PAL](platforms.md)
4. [Сценарии](use-cases.md)
5. [Замеры](benchmarks.md)
6. [Самосборка, CI и выпуски](selfhost.md)
7. [Языковой сервер и VS Code](language-server.md)
8. [Модули и LBMI](modules.md)

English pages: [../en/index.md](../en/index.md).

## Язык

Самособираемый драйвер поддерживает C++26 и часть возможностей черновика C++29. В [описании языка](language.md) собраны проверенные программы, ограничения и результаты каждого теста.

В Luna применяются именованные модули без препроцессора. Один и тот же драйвер [создаёт и импортирует LBMI](modules.md). Для вызовов между языками соберите объект с `-c` и передайте его компоновщику целевой платформы.

## Цели

| Цель | Образ | Драйвер |
|---|---|---|
| Linux x86-64 | ELF64 ET_EXEC | `Sources/Driver/Linux` |
| Windows x86-64 | PE32+ | `Sources/Driver/Windows` |
| NextOS x86-64 | Vela | `Sources/Driver/NextOS.cpp` |
| macOS x86-64 | Mach-O | `Sources/Driver/MacOS` |

Драйвер Linux также принимает `--target=linux|windows|macos|nextos`.
