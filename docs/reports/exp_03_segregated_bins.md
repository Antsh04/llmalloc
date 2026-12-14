# Phase III: Segregated Bins, RadixTree PageMap, and Dynamic Chunks (`exp/03`)

## 1. Objective & Test Environment

Replace the Phase II Next-Fit free-list (which degraded to `227 ns` under fragmentation and segfaulted on `munmap`ped
remainder chunks) with a segregated fixed-size bin allocator backed by dynamic `2 MiB` chunks and an atomic `RadixTree`,
then benchmark and profile against `glibc`, `tcmalloc`, and `jemalloc`.

- **Hardware / OS:** Intel Core i5-13500H (pinned to P-core 0 via `taskset -c 0`, ~4.56 GHz turbo), Ubuntu 26.04,
  `4096 B` pages
- **Tooling:** Google Benchmark v1.8.3 (`-O3 -march=native`, `--benchmark_min_warmup_time=0.5`), `perf`, `strace`,
  ASan + UBSan

---

## 2. Architecture (`exp/03`)

The initial `exp/03` prototype used a fixed `512 MiB` `MAP_POPULATE` arena (131,072-page cap, upfront kernel page
faults), 9 power-of-2 bins (`8–2048 B`), an in-page `128 B` `page_metadata` footer at `+3968` (leaving `3968 B`, fitting
only one `2048 B` block per page — 47% waste), and `std::bit_ceil` called before checking `sz > 2048` (~50% waste on
large chunks).

Before freezing `exp/03`, the layout and metadata path were rebuilt around lazy `2 MiB` chunks:

```text
[ 2 MiB Chunk (512 x 4 KB pages, lazy-mapped without MAP_POPULATE) ]
+--------------------------------------+------------------------------------------+
| Pages 0..15 (64 KB Metadata)         | Pages 16..511 (496 Full 4 KB Data Pages) |
| - 0..2047 B   : ChunkHeader          | - Full 4096 B usable per page            |
| - 2048..65535 : page_metadata[496]   | - 8 B bin:    512 blocks/page            |
|                 (128 B, 64 B aligned)| - 2048 B bin: 2 blocks/page (was 1)      |
+--------------------------------------+------------------------------------------+
```

1. **Dynamic `2 MiB` chunks:** Mapped lazily on demand (no `MAP_POPULATE`) and `munmap`ped when empty with 1-chunk
   hysteresis (`empty_chunk_count_ > 1`).
2. **Out-of-band metadata & cache-line packing:** Moving `page_metadata` into pages `0..15` restored full `4096 B` data
   pages and doubled `2048 B` density. Hot scalars and `page_block_bitmap[0..5]` sit in cache line 0 (`bytes 0..63`),
   and refill batching is capped at `MAX_BATCH = 4` so empty pages do not strand in `partial_filled_page`.
3. **3-level atomic `RadixTree` (`12+12+12` bits):** Maps `uintptr_t(ptr) >> 12` (48-bit VA) to tagged pointers
   (`page_metadata*` bit 0 = `0`, `CustomChunkMeta*` bit 0 = `1`). `CustomChunkMeta` is allocated from the `64 B` bin so
   page multiples like `ll_malloc(4096)` stay 1 page instead of spilling to `8192 B`. Header-inlined `RadixTree::lookup`
   rejects double-frees, interior pointers, and foreign pointers.
4. **C API & verification:** Implemented `ll_malloc`, `ll_free`, `ll_calloc`, `ll_realloc`, `ll_aligned_alloc`, and
   `ll_usable_size` in [`llmalloc.h`](../../src/include/llmalloc/llmalloc.h) with POSIX `errno` (`ENOMEM`/`EINVAL`),
   overflow/init guards, and Release LTO. All `16/16` unit tests pass under Release (`-Werror`) and ASan + UBSan.

---

## 3. Benchmarks (`seg_benchmark`)

Each allocator ran in an isolated process pinned to core 0 for clean `rss_mib`. The harness holds a ring buffer of
`8192` live blocks and times `free(oldest) + allocate(next_size)` per iteration with no `memset` in the loop.

- **SmallChurn:** 100% `8–2048 B`
- **MixedChurn:** 90% `8–2048 B`, 10% `2049–16384 B`

| Allocator                      | SmallChurn Latency | SmallChurn RSS | MixedChurn Latency | MixedChurn RSS |
|:-------------------------------|:------------------:|:--------------:|:------------------:|:--------------:|
| `llmalloc` (`exp/03`)          |     `15.2 ns`      |  `20.50 MiB`   |      `195 ns`      |  `19.36 MiB`   |
| `glibc malloc`                 |     `6.00 ns`      |  `18.32 MiB`   |     `6.00 ns`      |  `23.54 MiB`   |
| `tcmalloc` (`gperftools 2.15`) |     `5.96 ns`      |  `18.20 MiB`   |     `5.90 ns`      |  `23.52 MiB`   |
| `jemalloc` (`5.3.0`)           |     `4.30 ns`      |  `18.87 MiB`   |     `4.96 ns`      |  `50.98 MiB`   |

---

## 4. Profiling Findings

### SmallChurn (`15.2 ns` vs. `jemalloc` `4.30 ns`)

Cache and TLB misses are negligible: `perf stat` over `91.9M` iterations measured `126,174` `LLC-load-misses` (~
0.001/iter) and `66,726` `dTLB-load-misses` (~0.0007/iter). Branch mispredictions dominate instead:

| Metric (`--benchmark_min_time=1s` `perf stat`) |   `llmalloc` (`15.4 ns`)   |   `jemalloc` (`3.66 ns`)   |
|:-----------------------------------------------|:--------------------------:|:--------------------------:|
| IPC                                            |           `2.61`           |           `5.01`           |
| Branch Misses / Total Branches                 | `107.5M / 5.30B` (`2.03%`) | `15.1M / 10.79B` (`0.14%`) |

`perf record` attributed `70.08%` of branch misses to `bin_metadata::deallocate_block()` and `29.73%` to
`bin_metadata::allocate_block()`. Even after cache-line packing, inlining `RadixTree::lookup()`, and LTO, post-hardening
`SmallChurn` stays at `15.7–16.1 ns` (`glibc` `5.80 ns`, `tcmalloc` `5.93 ns`, `jemalloc` `3.64 ns`). Updating exact
bitmap and page-list state (`is_active`, `was_full`, `free_count == 0`) on every `alloc`/`free` creates ~50/50
unpredictable branches on `1024 B`/`2048 B` pages.

### MixedChurn (`195–209 ns`)

`strace -c -e mmap,munmap` over `100,000` iterations logged `11,486` `mmap` and `11,455` `munmap` calls (~4–5 µs/pair on
the 10% of requests `> 2048 B`). Immediate `munmap` keeps RSS lowest (`19.36 MiB`), but introduces a ~`200 ns` syscall
cliff versus `5.84–12.7 ns` in `glibc`, `jemalloc`, and `tcmalloc`.

---

## 5. Limits & `exp/04` Plan

`exp/03` is frozen here as a sanitizer-clean single-threaded backend. The remaining bottlenecks are structural and will
be addressed in `exp/04`:

| `exp/03` Bottleneck                                                                                       | `exp/04` Fix                                                                                                                                           |
|:----------------------------------------------------------------------------------------------------------|:-------------------------------------------------------------------------------------------------------------------------------------------------------|
| `2.03%` bitmap branch misses on hot `alloc`/`free` (`15.7–16.1 ns`).                                      | Header-inlined `tcache` singly-linked freelist (`~3–6 ns` target); `free()` resolves bins via `RadixTree`, sized `delete` skips lookup.                |
| Single unsynchronized `arena_manager` prevents multi-threaded scaling.                                    | Per-thread/CPU sharded arenas, `RadixTree`-routed remote-free queues.                                                                                  |
| `195–209 ns` `mmap`/`munmap` cliff and sub-page waste above `2048 B`.                                     | Carve `2–64 KB` multi-page spans from `2 MiB` chunks with a span coalescer (`> 64 KB` stays on `mmap`).                                                |
| Power-of-2 bins (`8–2048 B`) cause ~25% avg (~50% peak) internal waste.                                   | ~12.5% size-class spacing (4 sub-bins per doubling), capping internal fragmenatation at ~12.5–20%.                                                     |
| One live block pins a full `2 MiB` chunk; FIFO page selection scatters objects.                           | Refill `tcache` from lowest-address or fullest pages.                                                                                                  |
| Unpruned `32 KiB` `RadixTree` nodes, hardcoded 48-bit VA / `4096 B` pages, and `realloc`/alignment waste. | Prune empty `RadixTree` nodes on `clear()`, remove hardcoded VA/page limits, trim over-aligned padding, and reuse slack page capacity in `ll_realloc`. |