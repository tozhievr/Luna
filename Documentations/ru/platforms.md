# Платформы и PAL

PAL — платформенный слой. Программы Native говорят с узкой поверхностью `luna_*`. Стандартная библиотека говорит с `SDK/Luna/pal`.

## PAL самого компилятора

| Хост | Файлы и процесс |
|---|---|
| Linux | Прямые системные вызовы для `luna_read/write/open/close/stat/rename/unlink` |
| Windows | `Sources/Driver/Windows/Runtime.ixx` обходит PEB, находит kernel32 и реализует те же имена `luna_*` |
| macOS | Системные вызовы Darwin (`0x2000000 + n`). `Sources/Driver/MacOS/Native/Files.ixx` переводит флаги open Linux, которыми пользуется драйвер |

Пользовательские программы Windows с печатью через `Luna.IO` импортируют `SDK/Windows/Runtime.ixx`. Вход PE выравнивает стек, запускает инициализаторы, вызывает `main` и завершает процесс через `ExitProcess`.

Образы macOS используют `LC_MAIN`, сегмент `__PAGEZERO` и `libSystem`. Darwin `open` получает флаги BSD.

## PAL стандартной библиотеки

`SDK/Luna/pal` держит одну публичную поверхность: память, файлы, часы, потоки, синхронизация и управление процессом.

| Каталог | Роль |
|---|---|
| `pal/*.ixx` | Умолчание Windows, серверы NT и kernel32 в `pal/winnt` |
| `pal/linux` | Наложения Linux на `pal.posix` и `pal.linux.config` |
| `pal/darwin` | Наложения macOS на `pal.darwin.posix` и `pal.darwin.config` |
| `pal/nextos` | Процесс, память и ввод-вывод NextOS |

Примеры Native используют меньшие деревья SDK:

```sh
build/luna -I SDK/Linux Examples/Linux/Main.cpp -o build/example
build/luna --target=windows -I SDK/Windows Examples/Windows/Main.cpp -o build/example.exe
build/luna --target=macos -I SDK/MacOS Examples/MacOS/Main.cpp -o build/example.macho
```

`SDK/Linux/pal/io.ixx`, `SDK/Windows/pal/io.ixx` и `SDK/MacOS/pal/io.ixx` дают консоль и файлы поверх `luna_*`.

## ABI

- Код Native для Linux и macOS использует System V AMD64
- Код Native для Windows использует Microsoft x64
- `__luna_load_gs64` и `__luna_call` нужны среде Windows
