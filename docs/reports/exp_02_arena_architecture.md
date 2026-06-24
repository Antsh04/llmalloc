# Performance Evaluation Report: Custom Arena vs. Industry Allocators


---

## 1. Executive Summary
The objective of Phase II was to evaluate the latency characteristics and structural stability 
of a custom user-space **Next-Fit Coalescing Arena Allocator** under different load conditions. Testing was conducted to determine if a localized linear free-list
engine could consistently outperform general-purpose allocators (`glibc malloc`) and 
thread-caching architectures (`jemalloc`, `tcmalloc`).

### Core Findings
1. **Fast-Path Dominance:** For micro-allocations (8–64 bytes), the custom Next-Fit Arena successfully 
bypassed thread-synchronization locks and metadata overhead, achieving a **1.80x throughput advantage**
over `glibc malloc`.
2. **Latency Spike:** Under heavy fragmentation within the mid-tier payload regime (256–4096 bytes), 
the custom engine's latency degraded to **227 ns**, performing **2.4x slower** 
than `tcmalloc`.
3. **OS Fallback Destabilization:** At critical boundaries requiring custom mamp region invocation
(allocations escaping the 1GB primary block), the interaction between remainder page-space
slicing and the kernel's strictly aligned memory management unit (MMU) introduced fatal memory
faults ($SEGV$).

---

## 2. Benchmark Environment & Methodology

### Hardware Profile
* **CPU:** Intel Core i5-13500H (8 Cores / 12 Threads @ 4.6GHz)
* **L1 Cache:** 48 KB per core | **L2 Cache:** 1.25 MB per core | **L3 Cache:** 18 MB shared
* **Architecture:** x86_64 with native AVX2 and BMI2 support

### Tools Utilised
* **OS:** Linux 6.17.0-35-generic #35~24.04.1-Ubuntu
* **Kernel Page Size:** 4096 Bytes (4 KB)
* **Framework:** Google Benchmark v1.8.3
* **Compilation Profile:** `GCC 13.2.0`
* 
### Workload Chaos Generation
To simulate realistic fragmentation, the benchmark executed a **Setup Phase**:
1. Allocated $10,000$ sequential random-sized blocks via the target allocator.
2. Evicted every alternate block (`ptrs[i + 2] = nullptr`) to completely fragment the contiguous memory region, generating a layout of alternated free and allocated blocks.
3. Executed the hot-path allocation loop against pre-cached size matrices using bitwise masking (`& 8191`) to isolate search overhead from Random Number Generation ($RNG$) overhead.

---

## 3. Empirical Latency Matrix

The following data represents the mean execution time per allocation operation across simulated memory regimes,  :-
### Metric Overview Table
| Benchmark Target                 | Allocation Range | Target Iterations | Mean Latency | Throughput Multiplier (vs Glibc) |
|:---------------------------------| :---: | :---: | :---: | :---: |
| **bm_malloc_allocate**           | 8 - 64 B | 200,000 | 26.7 ns | 1.00x (Baseline) |
| `bm_arena_allocate`              | 8 - 64 B | 200,000 | **14.8 ns** | **1.80x Faster** |
| **bm_tcmalloc_allocate**         | 8 - 64 B | 200,000 | 13.1 ns | 2.03x Faster |
| **bm_jemalloc_allocate**         | 8 - 64 B | 200,000 | 12.0 ns | 2.22x Faster |
| *------------------------------* | *—* | *—* | *—* | *—* |
| **bm_malloc_allocate**           | 256 - 4096 B | 50,000 | 896.0 ns | 1.00x (Baseline) |
| `bm_arena_allocate`              | 256 - 4096 B | 50,000 | **227.0 ns** | **3.94x Faster** |
| **bm_jemalloc_allocate**         | 256 - 4096 B | 50,000 | 154.0 ns | 5.81x Faster |
| **bm_tcmalloc_allocate**         | 256 - 4096 B | 50,000 | **92.5 ns** | **9.68x Faster** |

---

## 4.  Performance & Failure Analysis

### 4.1 The Micro-Regime Win (8B - 64B)
For small allocation sizes, the Next-Fit allocator achieved the best latency of 14.8 ns. 
A key factor contributing to this result is the lack of cache validation and locking overhead
found in standard memory allocators. Additionally, because the free-list traversal distance was
small, most allocation requests were serviced with data already present in the L1 cache.
### 4.2 The $O(N)$ Traversal Penalty (256B - 4096B)
As payload thresholds escalated and the memory arena underwent fragmentation, 
the custom engine experienced a bottleneck.
* While it retained a 3.94x speedup over `glibc`, it lost significant performance to
`tcmalloc` ($227\text{ ns}$ vs $92.5\text{ ns}$), which performed best among the alloactor used for benchmaking.
* **Reason:** Next-Fit utilizes a linear search . Every allocation request 
requires the cursor to iterate sequentially through free nodes until a matching 
block satisfying the constraint is found. As the freelist list size scales, 
cache lines are invalidated, causing the performance to degrade to 
$O(N)$ complexity. Conversely, on researching we found that `tcmalloc` maps incoming size classes directly to 
independent custom size freelist.

### 4.3 OS Fallback Boundary Desynchronization (The $SEGV$ Root Cause)
Under long allocation cycles, when the primary 1GB block was completely exhausted,
the allocator invoked kernel fallback logic via secondary `mmap` calls in alloactor logic. This region 
causes an architectural vulnerability that led to runtime crashes during deallocation:

```text
                    [ Allocated Page Boundary: 4096 Bytes ]
+-------------------------------------------------+-----------------------------------+
|                                                 |                                   |
|       Block Payload + Metadata (3000 B)         |       Remainder Chunk (1080 B)    |
|                                                 |                                   |
+-------------------------------------------------+-----------------------------------+
^                                                 ^
|                                                 |
+--- Base Address                                 +--- Split Boundary
     (Aligned to 4KB)                                  • Offset: +3000 Bytes
                                                       • Status: Unaligned
                                                       • Action: Linked into Free List
```

1. **The Alignment Contradiction:** When a large request occurred, the allocator 
mapps a isolated 4KB page. The request 
consumed a partial slice, leaving a small remainder chunk (e.g., 1080 bytes). To optimize utilization, 
the code formatted this 
remainder as a free node and attached its address directly into the global `free list` .
2. **The Kernel Memory Rug-Pull:** When the primary pointer was passed to `deallocate()`, 
the allocator triggered its OS unmapping routine. The base address was passed to the kernel via `munmap`. 
Because the Linux MMU operates exclusively on page-aligned frames ($4096\text{ bytes}$),
**the kernel tore down the entire page frame**, freeing the virtual addresses.
3. **The Dangling Block:** The remainder free node sitting in the global doubly-linked 
list was not removed during this unmapping event. On the subsequent allocation iteration, 
the `last_searched_node` cursor attempted to traverse across this dead link, causing an instant, 
unrecoverable Segmentation Fault ($SEGV$) by attempting a `READ` operation on a destroyed virtual 
memory reference.

---

## 5. Decisions & Phase III Architecture

Based on the benchmark metrics and structural defects identified in Phase II,we can deduce taht 
**the Next-Fit Linear List architecture is deprecated** .
To achieve stability and eliminate $O(N)$ lookup degradation, 
the project is completely moving toward to a **Segregated Free-List (Fixed-Size Bin) Framework** in Phase III.

### Structural Refactoring Goals for Phase III
1. **True $O(1)$ Time Complexity:** Memory limits will map directly to static bins via bit-scanning intrinsics (`__builtin_clz`). Traversal loops are replaced by a zero-overhead array lookup.
2. **Elimination of Metapage Header Footprint:** Because every block within a dedicated bin possesses identical dimensional properties, the 8-byte `block_header` prefix will be completely stripped, saving cache lines.
3. **Isolated Page Slicing:** Pages fetched via kernel fallback paths will be partitioned into symmetrical, fixed-size chunks. Remainder blocks will no longer be generated or wired globally, eliminating the pointer alignment bugs that caused Phase II crashes.
