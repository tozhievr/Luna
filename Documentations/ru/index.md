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

Luna компилирует современный C++: **C++26** и черновик **C++29**. Философия, измеренное покрытие Native и таблицы выборки recode собраны в [language.md](language.md).

Native читает модули, шаблоны, классы и современные формы времени компиляции, которыми пользуется сам самособираемый компилятор. Препроцессор C остаётся вне этого языка. Чужие файлы `.o` остаются вне записи образа Native. Исторический маршрут lunac/Skarn описан отдельно в прежних заметках `Documentations/*.md`.

## Цели

| Цель | Образ | Драйвер |
|---|---|---|
| Linux x86-64 | ELF64 ET_EXEC | `Sources/Driver/Linux` |
| Windows x86-64 | PE32+ | `Sources/Driver/Windows` |
| macOS x86-64 | Mach-O | `Sources/Driver/MacOS` |

Драйвер Linux также принимает `--target=linux|windows|macos`.
