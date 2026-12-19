# llmalloc

[![CI](https://github.com/Antsh04/llmalloc/actions/workflows/ci.yml/badge.svg)](https://github.com/Antsh04/llmalloc/actions/workflows/ci.yml)

A high-performance C++23 user-space memory allocator built iteratively from raw OS `mmap` baselines toward a multi-threaded, NUMA-aware allocator.

## Architecture (Phase III — `exp/03`)

- **Dynamic 2 MiB Chunks (`arena_manager`):** Demand-paged 2 MiB chunks (`MAP_ANONYMOUS` without `MAP_POPULATE` to preserve lazy faulting and future NUMA first-touch), reclaiming empty chunks with 1-chunk hysteresis.
- **Out-of-Band `page_metadata`:** Each 2 MiB chunk reserves 16 metadata pages (`ChunkHeader` + `496 x 128B` cache-line-aligned `page_metadata`) and exposes 496 full `4 KB` data pages (`512` blocks at `8B`, `2` blocks at `2048B`).
- **Lock-Free-Ready 3-Level Radix Tree (`RadixTree`):** `12+12+12`-bit atomic PageMap over 48-bit VA space mapping `ptr >> 12` to tagged `{page_metadata* | CustomChunkMeta*}`, enabling $O(1)$ deallocation, double-free rejection, and interior/foreign-pointer safety.
- **Segregated Bins + Public C API:** Power-of-2 bins (`8 B – 2048 B`), direct `mmap` custom chunks (`> 2048 B`), and [`llmalloc.h`](src/include/llmalloc/llmalloc.h) (`ll_malloc`, `ll_free`, `ll_calloc`, `ll_realloc`, `ll_aligned_alloc`, `ll_usable_size`).

## Build & Verify

```bash
# Release build (-Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow) + tests
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure

# Sanitizer build (ASan + UBSan across llmalloc core + tests)
cmake -S . -B build-san -DCMAKE_BUILD_TYPE=Debug -DLLMALLOC_ENABLE_SANITIZERS=ON
cmake --build build-san -j
ctest --test-dir build-san --output-on-failure

# Benchmarks (vs glibc, jemalloc 5.3.0, tcmalloc 2.15)
./build/seg_benchmark
```

## Continuous Integration

GitHub Actions ([`ci.yml`](.github/workflows/ci.yml)) runs on **`ubuntu-26.04`** for pushes and PRs on `main`, `exp/**`, and `exp-*` tags:

| Job | Compiler | Config | Checks |
| :--- | :--- | :--- | :--- |
| `gcc / Release (LTO)` | GCC | `Release`, LTO `ON` | `-Werror -Wconversion -Wshadow` + `ctest` |
| `gcc / Debug (ASan+UBSan)` | GCC | `Debug`, ASan + UBSan + LSan | Strict runtime checks + `ctest` |
| `clang / Release (LTO)` | Clang | `Release`, LTO `ON` | `-Werror -Wconversion -Wshadow` + `ctest` |
| `clang / Debug (ASan+UBSan)` | Clang | `Debug`, ASan + UBSan + LSan | Strict runtime checks + `ctest` |
| `Standalone Library (No Deps)` | GCC | `Release`, tests/benchmarks `OFF` | Zero external dependencies build |

## Phase Progression

| Branch / Phase | Focus | Report |
| :--- | :--- | :--- |
| `exp/01-mmap-baseline` | Linux `mmap` + page-fault latency floor (`~1.23 us`) | [`exp_01_mmap_baseline.md`](docs/reports/exp_01_mmap_baseline.md) |
| `exp/02-bump-arena` | Next-Fit coalescing arena, fragmentation & SEGV postmortem | [`exp_02_arena_architecture.md`](docs/reports/exp_02_arena_architecture.md) |
| `exp/03_segregrated_list_bin` | Segregated bins, 2 MiB chunks, Radix Tree, C API | [`exp_03_segregated_bins.md`](docs/reports/exp_03_segregated_bins.md) |
| `exp/04` *(Planned)* | `tcache`, medium spans (`2KB–64KB`), sharded arenas, remote-free, `LD_PRELOAD` | — |
| `exp/05` *(Planned)* | Per-NUMA-node arenas, first-touch/`mbind`, cross-socket benchmarks | — |
