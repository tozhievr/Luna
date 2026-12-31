# Language, standards and coverage

Luna is a modern C++ compiler. The language contract is **C++26** as the current ISO revision and **C++29** as the draft that follows it. Sources are written in that dialect. Modules, concepts, `constexpr` evaluation and the later standard forms belong to the language Luna is built for.

There is no dialect switch for C++98, C++11, C++14, C++17, C++20 or C++23. The Native driver has no `--std` flag: a translation unit is read as contemporary C++. The historical lunac notes in this tree use `--std=26` and `--std=29` for the same two revisions.

## Philosophy

C++ already carries modules, a compile-time evaluation model, concepts and a standard library organised as modules. Luna takes that contemporary language as the starting point.

- A program is a graph of modules. `import` and `export` replace the preprocessor as the composition mechanism.
- Compile-time evaluation is part of ordinary code: `constexpr`, `consteval`, `if constexpr`, `static_assert`.
- Constraints belong on templates. Concepts and `requires` are the way to state a requirement.
- The standard library is the Luna module tree under `SDK/Luna`, with PAL for the host. System headers from another toolchain are a separate world.
- Coverage is measured. A construct is documented as accepted, executed, or still outside the current generator.

The self-hosted Native compiler is written in this same dialect. After the seed, Luna rebuilds itself from `Sources/` without a foreign C++ frontend.

## Two depths of the tree

| Surface | Role | Coverage |
|---|---|---|
| Native `build/luna` | Self-hosted compiler that ships for Linux, Windows and macOS | A working subset large enough to compile Luna itself, the examples and a growing set of modern C++ forms |
| Recode / lunac notes | Lexer, parser, semantics, Skarn and the `luna26.tsv` / `luna29.tsv` samples | Broader C++26 and draft C++29 sampling against the neighbouring lunac tests |

Native is the compiler you run as `build/luna`. The older `Documentations/*.md` pages describe the recode frontend, its `--std=26|29` modes and the sample tables. Those tables measure a neighbouring driver. They do not claim that Native already emits every sampled form.

## What Native executes today

These forms compiled and ran on Linux x86-64 with `build/luna` for the 1.0.0 notes:

- Free functions, overloads, namespaces, `using`, `auto`, trailing return types
- Classes and unions, constructors, methods, `const` methods, friends, overloaded operators
- Inheritance, virtual functions and `override`
- Pointers, references, arrays, `enum class`, `nullptr`, `bool`, floating point
- Templates of functions and simple constrained templates (`concept Ok = true`)
- Packs with `sizeof...`
- Lambdas, including captures
- `if` with initializer, `switch`, `do`/`while`, range-`for`
- Structured bindings
- `constexpr`, `consteval`, `if constexpr`, `static_assert`
- `noexcept`, `= default`, digit separators, raw string literals
- File modules named by path, `export` and `export import`

The compiler itself is the largest program in this subset: modules, templates, records and the Native generator all go through `build/luna`.

## What Native already parses, with emission still catching up

`-fsyntax-only` accepts more of contemporary C++ than the generator currently emits. Treat these as language surface that the frontend already sees, while a full Native image may still stop with a diagnostic:

- C++26 pack indexing `T...[0]`
- Draft `0o` octal literals
- Reflection tokens such as `^^int`
- Fold expressions and some `requires` bodies
- `goto`
- `operator<=>`
- `new` / `delete` without a visible allocation runtime
- `try` / `throw` without a linked exception runtime
- Coroutines with a full promise type
- `u8` string literals

Contracts `pre` / `post`, bit-fields and the preprocessor are outside the current Native grammar.

## Recode sampling for C++26 and C++29

The recode notes record partial support for both revisions. Default lunac mode is 26. Synonyms are `-std=c++26`, `-std=c++29` and `-std=c++2d`.

From [Documentations/README.md](../README.md) and [examples.md](../examples.md), the broader frontend sample includes:

| Area | Contemporary forms |
|---|---|
| C++26 | Pack indexing, structured bindings with packs, `template for`, reflection `^^T`, splicers `[:r:]`, selected `std::meta` expressions, `pre` / `post` contracts |
| Draft C++29 | `0o` literals, selected defaulted operators, pointer to reflection |

[tests.md](../tests.md) records the neighbouring LunaTests run: 1186 PASS of 1229 in mode 26, and 1242 PASS of 1285 in mode 29. PASS includes expected diagnostics. That sample does not prove complete ISO conformance.

## Library

`SDK/Luna` is a modular library: `std.core`, containers, traits, chrono, concurrency, text and `pal`. Native examples use the smaller `Luna.IO` modules. Full `import std;` needs the library modules on the `-I` path.

## How to read a diagnostic

Native reports the file, line and a short English reason, then stops before writing a new output image. `-fsyntax-only` checks the frontend. A successful syntax check is the first gate; execution of the image is the second.
