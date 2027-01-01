# Luna documentation

Luna Labs publishes Luna as a self-contained compiler. Native Luna reads C++ sources and modules, checks the supported subset, emits x86-64 code and writes a static image.

## Start here

1. [Build and run](../../README.md)
2. [Language, standards and coverage](language.md)
3. [Platforms and PAL](platforms.md)
4. [Use cases](use-cases.md)
5. [Benchmarks](benchmarks.md)
6. [Self-hosting, CI and releases](selfhost.md)
7. [Language server and VS Code](language-server.md)
8. [Modules and LBMI](modules.md)

Russian pages: [../ru/index.md](../ru/index.md).

## Language

The self-hosted driver supports C++26 and selected features of the C++29 draft. See [language.md](language.md) for tested programs, limits and per-case results.

Luna uses named modules without a preprocessor. Use the same driver to [build and import LBMI](modules.md). For calls across languages, emit an object with `-c` and use the target linker.

## Targets

| Target | Image | Driver |
|---|---|---|
| Linux x86-64 | ELF64 ET_EXEC | `Sources/Driver/Linux` |
| Windows x86-64 | PE32+ | `Sources/Driver/Windows` |
| NextOS x86-64 | Vela | `Sources/Driver/NextOS.cpp` |
| macOS x86-64 | Mach-O | `Sources/Driver/MacOS` |

The Linux driver also accepts `--target=linux|windows|macos|nextos`.
