# Luna Native modules

Use the same `luna` driver to build an interface, check a client and emit a program. From a source checkout, use `build/luna`. Run `luna --help` for the available options.

## From an interface to a call

Save this module as `Numbers.ixx`.

```cpp
export module Numbers;

export int twice(int x)
{
    return x * 2;
}
```

Save the client as `Main.cpp`.

```cpp
import Numbers;

int main()
{
    return twice(21) == 42 ? 0 : 1;
}
```

Run these commands in the same directory on Linux.

```sh
luna --std=29 --check Numbers.ixx
luna --std=29 --emit=bmi Numbers.ixx -o Numbers.bmi
luna --std=29 -fmodule-file=Numbers=Numbers.bmi --check Main.cpp
luna --std=29 -fmodule-file=Numbers=Numbers.bmi Main.cpp -o demo
./demo
```

Exit status 0 means the call returned 42. To produce a relocatable object, use `--emit=obj -o Main.o`. On Linux, `--runtime=linux` includes local syscall wrappers in the object. For ELF64 and COFF objects, `--npabi` adds a `.npabi.info` section.

## A separate implementation

Keep the declaration in `Numbers.ixx` and put the definition in `Implementation.cpp`. Use the same `Main.cpp` as above.

```cpp
export module Numbers;
export int twice(int x);
```

```cpp
module Numbers;

int twice(int x)
{
    return x * 2;
}
```

The implementation imports its primary interface implicitly. It can use non-exported module declarations. `static` names stay local to the file. An implementation cannot export names or accompany a private module fragment. Pass all units in one invocation, in any order, or replace the interface source with its LBMI mapping.

```sh
luna --std=29 Implementation.cpp Main.cpp Numbers.ixx -o demo
luna --std=29 --emit=bmi Numbers.ixx -o Numbers.bmi
luna --std=29 -fmodule-file=Numbers=Numbers.bmi Implementation.cpp Main.cpp -o demo
./demo
```

## Lookup and compatibility

- `-I dir` and `-fmodule-path=dir` add file module search roots. In the source tree, use `-I SDK/Linux` for `import Luna.IO;` and `--stdlib-dir=SDK/Luna` for the standard library.
- `--std=26` selects the default LBMI profile. Use `--std=29` throughout the build for the C++29 profile. Profile and platform checks do not imply complete standard coverage.
- Native writes LBMI v3. Full archives include interface source text and dependencies. Treat them as source distributions. With `--bmi-thin`, external archives are referenced by name and SHA-256. Place dependencies beside the parent as `Name.bmi` files or map them explicitly with `-fmodule-file`.
- Native validates the format and digest of LBMI v2 and v3 inputs. Declaration-only archives can supply executable scalar functions in the supported x86-64 subset of LMIR v1. Clang PCM and LBMI are separate formats.
- `--check` checks the input and its dependencies. Build and run the client to exercise imported implementations. Catch Native exceptions before returning across a foreign interface.
- The old LMIR v1 fence instruction has no memory order. Native rejects it. Rebuild this module from source for the selected target.

Run `python3 -m Tools.check_lbmi` from the repository root. It constructs both archive versions and runs Native with no external compiler on its search path. Run `python3 -m Tools.check_native_sdk --all` to exercise all SDK modules and library examples.
