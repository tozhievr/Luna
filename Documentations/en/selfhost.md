# Self-hosting, CI and releases

## Linux

```sh
python3 Tools/host.py
sh Tools/selfhost.sh
python3 -m Tools.check_linux
```

`Tools/host.py` amalgamates the Native modules, builds `build/seed` with the host C++ compiler and then runs the three-stage self-host.

## Windows

Linux can emit the first `luna.exe`:

```sh
build/luna --target=windows -I Sources Sources/Driver/Windows/Main.cpp -o build/luna.exe
```

On Windows:

```sh
build\luna.exe -I Sources Sources\Driver\Windows\Main.cpp -o build\luna2.exe
```

`Tools/selfhost_windows.sh` compares stage 2 and stage 3. Wine can run the same binaries on Linux.

## macOS

The Darwin image is x86-64 Mach-O. Apple Silicon runners execute it with Rosetta.

```sh
build/luna --target=macos -I Sources Sources/Driver/MacOS/Main.cpp -o build/luna-darwin
LUNA_RUN='arch -x86_64' sh Tools/selfhost_macos.sh build/luna-darwin
```

## Continuous integration

`.github/workflows/ci.yml` builds the Linux seed, self-hosts, runs the Linux example, cross-compiles Windows and macOS compilers, then self-hosts those compilers on `windows-latest` and `macos-latest`. The `language-server` job installs Clang 23 or newer, builds Luna LS, packs the VS Code extension and uploads `luna-ls`, `luna-ls-worker` and the `.vsix`.

## Releases

`.github/workflows/release.yml` runs on `main`:

1. Read `VERSION` (first public value `1.0.0`)
2. If `v1.0.0` is free, publish that tag
3. Otherwise bump the patch number, write `VERSION`, commit `[skip ci]`
4. Build Linux, Windows and macOS packages
5. Build Luna LS and the VS Code extension, then put `luna-ls`, `luna-ls-worker` and `luna-ls-<version>-linux-x64.vsix` into the Linux archive
6. Create a GitHub Release and upload the archives plus the `.vsix`

`python3 Tools/release.py` prints the tag that the workflow will use.
