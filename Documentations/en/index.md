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

Luna compiles contemporary C++: **C++26** and the **C++29** draft. The philosophy, measured Native coverage and the recode sample tables are in [language.md](language.md).

Native reads modules, templates, classes and the modern compile-time forms that the self-hosted compiler itself uses. The C preprocessor stays outside this language. Foreign `.o` files are outside the Native image writer. The historical lunac/Skarn route is documented separately in the older `Documentations/*.md` notes.

## Targets

| Target | Image | Driver |
|---|---|---|
| Linux x86-64 | ELF64 ET_EXEC | `Sources/Driver/Linux` |
| Windows x86-64 | PE32+ | `Sources/Driver/Windows` |
| macOS x86-64 | Mach-O | `Sources/Driver/MacOS` |

The Linux driver also accepts `--target=linux|windows|macos`.
