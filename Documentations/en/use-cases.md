# Use cases

## Teach a self-hosted compiler

`Tools/selfhost.sh` rebuilds Luna three times and keeps the result only when stage 2 and stage 3 match. The same idea is packaged for Windows and macOS. This is the shortest way to show that the compiler can reproduce itself.

## Ship a static command-line tool

Native Luna writes one image with no dynamic loader on Linux. A small tool can print with `Luna.IO`, read files through `luna_open` and exit with a status code. See `Examples/Linux/Main.cpp`.

## Cross compile from a Linux workstation

A Linux `build/luna` can emit PE32+ and Mach-O:

```sh
build/luna --target=windows -I SDK/Windows Examples/Windows/Main.cpp -o dist/example.exe
build/luna --target=macos -I SDK/MacOS Examples/MacOS/Main.cpp -o dist/example.macho
```

CI uses that path to seed Windows and macOS jobs.

## Use the standard library PAL

Hosted or lunac builds that consume `SDK/Luna` select a PAL tree:

- Windows: default `pal/*.ixx`
- Linux: `pal/linux`
- macOS: `pal/darwin`

The public names stay `luna::pal::open_file`, `heap_alloc`, `thread_spawn` and the rest.

## Compare generated code with Clang

`Documentations/SelfhostBenchmarks.md` and `Benchmarks/selfhost.csv` record Native versus Clang on integer kernels. Use those tables when you need a measured baseline, then rerun the benchmark tools on your machine.

## Keep a signed research path

SEAL/X and SEAL/L remain available through `luna-seal` for images that a publisher signs. Native Linux, Windows and macOS programs are ordinary unsigned executables.
