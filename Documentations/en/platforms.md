# Platforms and PAL

PAL is the platform layer. Native programs talk to a small `luna_*` surface. The standard library talks to `SDK/Luna/pal`.

## Native compiler PAL

| Host | File and process services |
|---|---|
| Linux | Direct syscalls injected for `luna_read/write/open/close/stat/rename/unlink` |
| Windows | `Sources/Driver/Windows/Runtime.ixx` walks the PEB, resolves kernel32 and implements the same `luna_*` names |
| macOS | Darwin syscalls (`0x2000000 + n`). `Sources/Driver/MacOS/Native/Files.ixx` translates Linux open flags used by the driver |

Windows user programs that print through `Luna.IO` import `SDK/Windows/Runtime.ixx`. The PE entry stub aligns the stack, runs initializers, calls `main` and finishes through `ExitProcess`.

macOS images use `LC_MAIN`, a `__PAGEZERO` segment and `libSystem`. Darwin `open` receives BSD flags.

## Standard library PAL

`SDK/Luna/pal` keeps one public surface: memory, files, clocks, threads, synchronisation and process control.

| Directory | Role |
|---|---|
| `pal/*.ixx` | Windows default, NT and kernel32 backends in `pal/winnt` |
| `pal/linux` | Linux overlays on `pal.posix` and `pal.linux.config` |
| `pal/darwin` | macOS overlays on `pal.darwin.posix` and `pal.darwin.config` |
| `pal/nextos` | NextOS process, memory and I/O |

Native examples use the smaller SDK trees:

```sh
build/luna -I SDK/Linux Examples/Linux/Main.cpp -o build/example
build/luna --target=windows -I SDK/Windows Examples/Windows/Main.cpp -o build/example.exe
build/luna --target=macos -I SDK/MacOS Examples/MacOS/Main.cpp -o build/example.macho
```

`SDK/Linux/pal/io.ixx`, `SDK/Windows/pal/io.ixx` and `SDK/MacOS/pal/io.ixx` expose console and file helpers on top of `luna_*`.

## ABI

- Linux and macOS Native code uses the System V AMD64 ABI
- Windows Native code uses the Microsoft x64 ABI
- `__luna_load_gs64` and `__luna_call` exist for the Windows runtime
