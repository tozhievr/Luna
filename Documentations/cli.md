# Справка этой сборки lunac

```text
lunac 1.0.0 — LunaC++ / Light C++26 Native Compiler
  Target architecture : x86_64 (Windows COFF/PE, Linux ELF64, Baremetal Flat, Live JIT), WebAssembly
  Optimizer           : 4-level (O0..O3), Graph-Coloring RA, SLP SIMD, Streaming LMIR LTO
  archdb CPU profiles : SKL(256-bit) ICL(512-bit) ADL-P(256-bit) ZEN3(256-bit) ZEN4(512-bit) ZEN5(512-bit)

USAGE:
  lunac [options] <inputs...> [-o <output>]
  lunac --run -e "int main() { return 42; }"

MODES & OUTPUT:
  -o, --output <path>       Write output to <path>
  -c                        Compile to object file (.obj / .o)
  -S                        Emit x86-64 assembly listing (.s)
  -r, --run                 Compile and execute entry point in live JIT
  --check                   Run frontend, sema, and MIR verification only
  --emit=<kind>             exe | obj | asm | mir | lmir | bmi | flat | wasm | jit | check | deps
  --profile=<name>          debug | release | release-max | size | win11-native | nextos-kernel
  --config=<path>           Load key=value compiler config file
  @<file.rsp>               Expand compiler flags from response file
  --std=<26|29>             Language revision (default: 26)
  -std=<c++26|c++29|c++2d>  Alias for --std
  --experimental            Enable experimental C++ extensions
  --stdlib=<mode>           auto | win11 | nextos | core | none
  --stdlib-dir=<dir>        Override standard library module root
  --diag-format=<fmt>       text | json | gelly
  -Werror / -w              Treat warnings as errors / suppress warnings
  -fmodule-path=<dir>       Add module search directory
  -fmodule-file=<M>=<path>  Map module M to precompiled BMI
  --depfile=<path>          Write build dependency file
  --time-trace=<path>       Write Chrome Trace JSON phase profile
  --print-cache-key         Print deterministic content-addressed cache key

GELLY BUILD-SYSTEM INTEROP (gelly-lunac-v1):
  --lint                    Run LunaLint in-process on the compiler's own session
  --lint-config=<file>      lint.toml (default: nearest lint.toml above the first input)
  --plugin-dir=<dir>        Directory for i18n DLL plugins
  --gelly-capabilities      Emit JSON compiler capabilities manifest
  --gelly-scan-deps         Scan C++26 module deps as P1689/Gelly JSON
  --gelly-plan              Plan parallel module build waves as JSON
  --gelly-daemon            Start persistent NDJSON RPC daemon on stdio
  -e, --eval <code>         Compile inline C++ source snippet
  -x <lang>                 Force input kind: cpp | mir | lmir

OPTIMIZATION & TARGET:
  -O0, -O1, -O2, -O3        Optimization level (default: -O2)
  -mcpu=<profile>           generic | skylake | icelake | alderlake | zen3 | zen4 | zen5
  --target=<os>             windows | linux | nextos | baremetal (default: host)
  --vela-package=<id>       NextOS package id (default dev.local.app)
  --vela-publisher=<hex>    Publisher digest (default all zeros for development)
  --vela-page=<bytes>       NextOS page size (4096 or 16384)
  --image-base=<address>    Load address for flat/PE (decimal or 0x...)
  --flat-include-bss        Append zero-initialized storage to .bin
  --obj-format=<fmt>        default | coff | elf64

STREAMING LTO & LINKING:
  --lto, -lto, -flto / --no-lto  Enable/disable whole-program Micro-IR LTO
  --entry=<symbol>          Entry point symbol (default: main)
  --export=<symbol>         Preserve symbol as an LTO export root
  --no-internalize          Keep non-root globals externally visible in LTO
  --no-wpdce                Disable Whole-Program Dead Code Elimination
  -l <lib>                  Link static library / archive
  --dll=<name>              Import symbols from Windows DLL
  --dll-dir=<dir>           Search directory for Windows DLLs
  --gui                     Emit Windows GUI subsystem PE image

DIAGNOSTICS & INSPECTION:
  --lang=<en|ru>            Diagnostic language (default: en)
  --color=<auto|always|never> ANSI color output
  --dump-ir                 Print optimized MIR to stdout
  --dump-asm                Print x86-64 assembly to stdout
  --time-passes             Show per-phase timing breakdown
  --no-verify               Skip MIR verifier pass
  -v, --verbose             Verbose compilation summary
  -h, --help                Show this help message
  -V, --version             Show compiler version and archdb profiles
```
