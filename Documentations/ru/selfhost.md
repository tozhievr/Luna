# Самосборка, CI и выпуски

## Linux

```sh
python3 Tools/host.py
sh Tools/selfhost.sh
python3 -m Tools.check_linux
```

`Tools/host.py` собирает модули Native в один файл, строит `build/seed` хостовым компилятором C++ и запускает трёхступенчатую самосборку.

## Windows

Linux может выпустить первый `luna.exe`:

```sh
build/luna --target=windows -I Sources Sources/Driver/Windows/Main.cpp -o build/luna.exe
```

На Windows:

```sh
build\luna.exe -I Sources Sources\Driver\Windows\Main.cpp -o build\luna2.exe
```

`Tools/selfhost_windows.sh` сравнивает второе и третье поколения. Wine запускает те же файлы на Linux.

## macOS

Образ Darwin — Mach-O x86-64. Раннеры Apple Silicon исполняют его через Rosetta.

```sh
build/luna --target=macos -I Sources Sources/Driver/MacOS/Main.cpp -o build/luna-darwin
LUNA_RUN='arch -x86_64' sh Tools/selfhost_macos.sh build/luna-darwin
```

## Непрерывная интеграция

`.github/workflows/ci.yml` собирает посев Linux, выполняет самосборку, запускает пример Linux, кросс-собирает компиляторы Windows и macOS и самособирает их на `windows-latest` и `macos-latest`. Задача `language-server` ставит Clang 23 или новее, собирает Luna LS, упаковывает расширение VS Code и публикует `luna-ls`, `luna-ls-worker` и `.vsix`.

## Выпуски

`.github/workflows/release.yml` работает на `main`:

1. Читает `VERSION` (первое публичное значение `1.0.0`)
2. Если тег `v1.0.0` свободен, публикует его
3. Иначе увеличивает patch, записывает `VERSION`, делает коммит `[skip ci]`
4. Собирает пакеты Linux, Windows и macOS
5. Собирает Luna LS и расширение VS Code и кладёт `luna-ls`, `luna-ls-worker` и `luna-ls-<version>-linux-x64.vsix` в Linux-архив
6. Создаёт GitHub Release и загружает архивы вместе с `.vsix`

`python3 Tools/release.py` печатает тег, который возьмёт workflow.
