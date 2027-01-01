# Language and coverage

The self-hosted `luna` compiler supports two module profiles. `--std=26` is the default. `--std=29` enables selected draft features. Use the same profile for an interface, its dependencies and its clients.

## Modules and source text

A program is a graph of named modules. Use `import` for a dependency, `export` for a public declaration and `export import` for a public dependency. The [module guide](modules.md) builds a small library and a client.

Luna has no preprocessing phase. It rejects directives, header imports and attempts to splice physical lines with a backslash. A wrapper or code generator must preserve these rules. Use `import std.traits;` for type traits and `import std.meta;` for reflection. The SDK lives in `SDK/Luna`.

## Input and output

Save this example as `Scan.cpp`. Use `import std.text;` for `std::print`, `std::println` and typed input. This program prints `42!`. The exclamation mark is the unconsumed suffix.

```cpp
import std.text;

int main()
{
    auto row = std::scan<int, int>("19 23!", "{} {}");
    if (!row) return 1;
    auto [a, b] = row->values();
    std::println("{}{}", a + b, row->range());
}
```

```sh
build/luna --stdlib-dir=SDK/Luna Scan.cpp -o build/scan
build/scan
```

Luna implements part of the [P1729R5 proposal](https://www.open-std.org/jtc1/sc22/wg21/docs/papers/2024/p1729r5.html). `std::scan` reads text supplied by the caller. Check the result before using `value()` for one field, `values()` for a tuple or `range()` for the suffix. On failure inspect `error().error_code()`. Keep the source alive while using views into it.

Luna also provides `std::input()` for a line, `std::input<int, int>()` for two fields from standard input and `std::prompt<int, int>("coordinates? ", "{},{}")` for a prompt and a custom format. Run `python3 -m Tools.check_text` to test both language profiles.

## Target instructions

Run `luna -O3 --print-target-features` to inspect the selected features. The default `-march=auto` checks the local CPU and OS state when compiling for the host. Cross builds default to x86-64 with SSE2. Use `-march=x86-64` for a portable binary. `-march=native` requires the host target.

`-O2` and `-O3` vectorize supported loops. `-fno-vectorize` disables this pass. `-mprefer-vector-width=128`, `256` or `512` limits its width. `-ffp-contract=off` prevents implicit contraction of a multiply and an add. An explicit `std::fma` still performs one rounding. Use `-mno-avx512f` or `-mno-fma` to disable individual instruction sets.

## What the tests cover

- Functions, overloaded operators, templates, packs, concepts, lambdas, structured bindings and coroutines.
- `constexpr`, `consteval`, `static_assert`, reflection of types, fields and bases, and selected `pre`, `post` and `contract_assert` checks.
- Record layout, bit-fields, lifetime, reference binding, multiple inheritance, virtual dispatch and shared virtual bases. A class combining virtual bases with virtual methods currently produces a diagnostic.
- Native `throw`, `try` and `catch`, including cleanup of members and array elements if construction fails. Keep exceptions within Native calls. The compiler does not unwind arbitrary foreign frames. An uncaught exception terminates the program.

For example, both paths through this class hierarchy refer to a single subobject.

```cpp
import std.traits;

struct Root { int value = 1; };
struct Left : virtual Root {};
struct Right : virtual Root {};
struct Leaf : Left, Right {};

static_assert(std::is_virtual_base_of_v<Root, Leaf>);
static_assert(!std::is_standard_layout_v<Leaf>);

int main()
{
    Leaf object;
    object.Left::value = 42;
    return object.Right::value == 42 ? 0 : 1;
}
```

## Reproduce the measurements

From the repository root, use the self-hosted driver in `build/luna`.

```sh
python3 -m Tools.check_language
python3 -m Tools.check_linux
python3 -m Tools.check_atomics
python3 -m Tools.check_native_sdk --all
python3 -m Tools.coverage --suite ../lunacpp/luna-tests --include-library
```

The last command needs the external LunaTests checkout. It saves the unfiltered results in `build/Coverage` and returns a failure status when any case disagrees with its expected result.

| Profile | Passed | Cases | Results |
|---|---:|---:|---|
| C++26 | 1242 | 1244 | [native26.tsv](../native26.tsv) |
| C++29 | 1298 | 1300 | [native29.tsv](../native29.tsv) |

Both profiles reject `language/splice_line`, which joins two physical lines inside an identifier, and `modules/global_fragment`, which includes a system header. Both remain marked `FAIL`. A passing result can mean an expected diagnostic, a successful check or a program run. The stage column distinguishes these cases. The historical measurements in [tests.md](../tests.md) cover an earlier driver.

For new code, run `luna --check` first, then build and execute the client. A check alone does not exercise every template instantiation, imported implementation or target instruction.
