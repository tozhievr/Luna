<p align="center">
  <img src="assets/logo.svg" alt="Luna Labs" width="320"/>
</p>

<p align="center">
  <img alt="Version 1.0.3" src="https://img.shields.io/badge/version-1.0.3-6C5CE7"/>
  <img alt="License MIT" src="https://img.shields.io/badge/license-MIT-2ECC71"/>
  <img alt="Linux x86-64" src="https://img.shields.io/badge/Linux-x86--64-FCC624?logo=linux&logoColor=black"/>
  <img alt="Windows x86-64" src="https://img.shields.io/badge/Windows-x86--64-0078D4?logo=windows&logoColor=white"/>
  <img alt="macOS x86-64" src="https://img.shields.io/badge/macOS-x86--64-000000?logo=apple&logoColor=white"/>
  <img alt="Self-hosted" src="https://img.shields.io/badge/self--hosted-yes-8B7CFF"/>
  <img alt="Languages EN RU" src="https://img.shields.io/badge/docs-EN%20%7C%20RU-4C3BCF"/>
  <img alt="C++26 and C++29" src="https://img.shields.io/badge/C%2B%2B-26%20%2F%2029-6C5CE7"/>
</p>

<p align="center">
  <a href="README.ru.md">Русская версия</a>
  ·
  <a href="Documentations/en/index.md">Documentation</a>
  ·
  <a href="Documentations/en/language.md">Language</a>
  ·
  <a href="Documentations/en/benchmarks.md">Benchmarks</a>
  ·
  <a href="Documentations/en/use-cases.md">Use cases</a>
</p>

# Luna

**Luna has no preprocessor.** Load named modules with `import` and `export import`. For example, `std.scalar` provides `std::size_t`. Directives, macros and header inclusion are outside the language.

Luna is an independent compiler project from **Luna Labs**. Native Luna compiles contemporary C++ — **C++26** and the **C++29** draft — to static x86-64 images for Linux, Windows, macOS and NextOS. After the first build, Luna rebuilds itself from source and the SDK without libc, an external assembler or a linker.

Luna is a modern-only language. Modules, concepts, compile-time evaluation and the C++26/29 surface are the contract. Older dialects from C++98 through C++23 sit outside that contract. Coverage of the shipping Native compiler and the wider recode samples is written up in [Documentations/en/language.md](Documentations/en/language.md).

See [VERSION](VERSION) for the source version. Run `luna --version` to check an installed compiler.

## Highlights

- Self-hosted Native driver for Linux ELF64, Windows PE32+ and macOS Mach-O
- [Modules and LBMI](Documentations/en/modules.md) — `luna --emit=bmi`, `--check`, `--emit=obj`
- Contemporary C++26/29: modules, templates, concepts, classes, `constexpr`
- Separate module implementations and `export import`
- [Typed input and output](Documentations/en/language.md#input-and-output) with `import std.text;`
- [Automatic x86-64 feature selection](Documentations/en/language.md#target-instructions) with `luna -O3 --print-target-features`
- PAL for the standard library on Windows, Linux, macOS and NextOS
- Cross compilation from Linux with `--target=windows`, `--target=macos` and `--target=nextos`
- Measured against Clang on the Native x86-64 path

## Quick start

Linux x86-64, with a host C++23 compiler only for the first seed:

```sh
python3 Tools/host.py
build/luna --version
build/luna -I SDK/Linux Examples/Linux/Main.cpp -o build/example
build/example
```

Expected output: `Sum = 42`.

Rebuild the compiler with itself:

```sh
sh Tools/selfhost.sh
```

Cross compile from Linux:

```sh
build/luna --target=windows -I SDK/Windows Examples/Windows/Main.cpp -o build/example.exe
build/luna --target=macos -I SDK/MacOS Examples/MacOS/Main.cpp -o build/example.macho
build/luna --target=nextos --vela-package=dev.example.sum -e 'int main(){return 42;}' -o build/Sum.vela
```

In a full checkout, `python3 -m Tools.build --target nextos --test` builds both Vela images and runs them in the NextOS queue simulator on Linux.

Windows and macOS packages ship a native `luna` that compiles `Sources/Driver/Windows` or `Sources/Driver/MacOS`.

The Linux release also ships Luna LS and the VS Code extension:

```sh
python3 Tools/package_ide.py
```

## Documentation

| Topic | English | Русский |
|---|---|---|
| Overview | [Documentations/en](Documentations/en/index.md) | [Documentations/ru](Documentations/ru/index.md) |
| Language and standards | [language](Documentations/en/language.md) | [язык](Documentations/ru/language.md) |
| Platforms and PAL | [platforms](Documentations/en/platforms.md) | [платформы](Documentations/ru/platforms.md) |
| Use cases | [use cases](Documentations/en/use-cases.md) | [сценарии](Documentations/ru/use-cases.md) |
| Benchmarks | [benchmarks](Documentations/en/benchmarks.md) | [замеры](Documentations/ru/benchmarks.md) |
| Self-hosting and CI | [self-host](Documentations/en/selfhost.md) | [самосборка](Documentations/ru/selfhost.md) |
| Language server and VS Code | [language server](Documentations/en/language-server.md) | [языковой сервер](Documentations/ru/language-server.md) |

Deep notes on Native, SEAL, Skarn and the historical recode tree remain in [`Documentations/`](Documentations/README.md).

## Repository layout

| Path | Role |
|---|---|
| `Sources/Native` | x86-64 generator, PE and Mach-O writers |
| `Sources/Driver/Linux` | Linux self-hosted driver and `--target` |
| `Sources/Driver/Windows` | Windows driver and kernel32 runtime |
| `Sources/Driver/MacOS` | Darwin driver and syscall PAL |
| `SDK/Luna/pal` | Standard-library platform layer |
| `SDK/Linux`, `SDK/Windows`, `SDK/MacOS` | Native I/O modules |
| `Examples` | Small programs for each Native target |
| `Tools` | Seed build, self-host, checks, release tag |
| `Cppls`, `Host` | Luna LS language server and host analysis frontend |
| `vscode` | VS Code extension for Luna LS |
| `.github/workflows` | CI, self-host and GitHub Releases |

## License

MIT. See [LICENSE](LICENSE).
