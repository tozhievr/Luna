# Сценарии

## Показать самособираемый компилятор

`Tools/selfhost.sh` трижды пересобирает Luna и сохраняет результат только при совпадении второго и третьего поколений. Та же схема есть для Windows и macOS. Это самый короткий способ показать, что компилятор воспроизводит сам себя.

## Поставить статическую консольную утилиту

Native Luna на Linux пишет один образ без динамического загрузчика. Небольшая утилита печатает через `Luna.IO`, читает файлы через `luna_open` и завершается кодом. См. `Examples/Linux/Main.cpp`.

## Кросс-сборка с рабочей станции Linux

Linux `build/luna` выпускает PE32+ и Mach-O:

```sh
build/luna --target=windows -I SDK/Windows Examples/Windows/Main.cpp -o dist/example.exe
build/luna --target=macos -I SDK/MacOS Examples/MacOS/Main.cpp -o dist/example.macho
```

CI использует этот путь, чтобы посеять задания Windows и macOS.

## Взять PAL стандартной библиотеки

Сборки lunac, которые берут `SDK/Luna`, выбирают дерево PAL:

- Windows: умолчание `pal/*.ixx`
- Linux: `pal/linux`
- macOS: `pal/darwin`

Публичные имена остаются `luna::pal::open_file`, `heap_alloc`, `thread_spawn` и остальные.

## Сравнить код с Clang

`Documentations/SelfhostBenchmarks.md` и `Benchmarks/selfhost.csv` хранят Native рядом с Clang на целочисленных ядрах. Эти таблицы дают измеренную базу, затем инструменты замера можно повторить на своей машине.

## Сохранить исследовательский путь с подписью

SEAL/X и SEAL/L остаются доступны через `luna-seal` для образов, которые подписывает издатель. Обычные программы Native для Linux, Windows и macOS — неподписанные исполняемые файлы.
