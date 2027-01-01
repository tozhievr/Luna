# Benchmarks

The [text I/O study](../TextBenchmarks.md) compares Luna 1.0.3 with an earlier build, Clang, GCC and GHC. See the [raw samples](../../Benchmarks/Text-1.0.3.json) for all 405 timings.

Native Luna is measured on Linux x86-64 against Clang 24. The tables below summarise the self-hosted Native run. Raw pairs live in `Benchmarks/`.

A time difference of 3% or less, relative to the smaller time, counts as a tie. Bold cells in the source notes are wins in every repeat.

## Self-hosted Native versus Clang

Machine: Intel Core i5-11260H, CPU 4, 31 December 2026. Both compilers read one source from stdin and write ELF64 to stdout.

Execution, 33 paired samples per cell. Triples are **Luna wins / ties / Clang wins**.

| Kernel | O0 | O1 | O2 | O3 |
|:---|---:|---:|---:|---:|
| affine | 28 / 4 / 1 | 4 / 28 / 1 | 7 / 22 / 4 | 0 / 33 / 0 |
| branch | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** |
| common | 9 / 24 / 0 | 3 / 28 / 2 | 4 / 28 / 1 | 1 / 30 / 2 |
| dot | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** |
| fold | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** |
| mask | **33 / 0 / 0** | 2 / 30 / 1 | 3 / 29 / 1 | 4 / 25 / 4 |
| max | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** |
| mix | 13 / 20 / 0 | 4 / 27 / 2 | 2 / 30 / 1 | 3 / 29 / 1 |
| poly | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** |
| select | **33 / 0 / 0** | 4 / 27 / 2 | 2 / 30 / 1 | 2 / 29 / 2 |
| serial | 3 / 30 / 0 | **33 / 0 / 0** | 2 / 29 / 2 | 0 / 32 / 1 |
| shift | **33 / 0 / 0** | 4 / 26 / 3 | 1 / 29 / 3 | 2 / 28 / 3 |
| sum | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** | **33 / 0 / 0** |

Full write-up: [SelfhostBenchmarks.md](../SelfhostBenchmarks.md). Earlier Clang comparisons: [Benchmarks.md](../Benchmarks.md), [PlatformBenchmarks.md](../PlatformBenchmarks.md).

## How to rerun

```sh
python3 -m Tools.benchmark
python3 -m Tools.compare --input Benchmarks/results.csv --tolerance 1.5
```

Clang and GNU binutils are required for the comparison tools. The Native compiler itself does not need them.

## What the numbers cover

The published kernels measure generated integer code, not compile-time of the whole driver and not Windows or macOS images. Platform bring-up is checked by self-host and example runs in CI.
