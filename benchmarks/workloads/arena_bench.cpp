#include <benchmark/benchmark.h>
#include <random>
#include <vector>
#include "core/arena.h"

extern "C" {
void *je_malloc(size_t size);

void je_free(void *ptr);

void *tc_malloc(size_t size);

void tc_free(void *ptr);
}

constexpr std::size_t static_arena_size = 1024 * 1024 * 1024; // 1GB
constexpr std::size_t pre_alloc_count = 10000;
constexpr std::size_t rng_cache_size = 8192; // Power of 2 for bitwise masking


// 01: Custom Next-Fit Arena Allocator
static void bm_arena_allocate(benchmark::State &state) {
    const std::size_t min_size = state.range(0);
    const std::size_t max_size = state.range(1);

    mm_arena::core::arena_manager arena;
    arena.arena_init(static_arena_size);

    std::mt19937 generator(1337);
    std::uniform_int_distribution<std::size_t> size_dist(min_size, max_size);

    std::vector<std::size_t> random_sizes;
    random_sizes.reserve(rng_cache_size);
    for (int i = 0; i < rng_cache_size; ++i) {
        random_sizes.push_back(size_dist(generator));
    }

    std::vector<void *> setup_ptrs;
    setup_ptrs.reserve(pre_alloc_count);
    for (int i = 0; i < pre_alloc_count; ++i) {
        setup_ptrs.push_back(arena.allocate(size_dist(generator)));
    }

    for (size_t i = 0; i < setup_ptrs.size(); i += 2) {
        if (setup_ptrs[i] != nullptr) {
            arena.deallocate(setup_ptrs[i]);
            setup_ptrs[i] = nullptr;
        }
    }

    std::vector<void *> hotpath_ptrs;
    hotpath_ptrs.reserve(state.max_iterations);
    std::size_t index = 0;

    for (auto _: state) {
        void *ptr = arena.allocate(random_sizes[index++ & (rng_cache_size - 1)]);
        benchmark::DoNotOptimize(ptr);
        hotpath_ptrs.push_back(ptr);
    }

    for (void *p: hotpath_ptrs) {
        if (p != nullptr) arena.deallocate(p);
    }
    for (void *p: setup_ptrs) {
        if (p != nullptr) arena.deallocate(p);
    }
}


// 02: Standard Glibc Malloc
static void bm_malloc_allocate(benchmark::State &state) {
    const std::size_t min_size = state.range(0);
    const std::size_t max_size = state.range(1);

    std::mt19937 generator(1337);
    std::uniform_int_distribution<std::size_t> size_dist(min_size, max_size);

    std::vector<std::size_t> random_sizes;
    random_sizes.reserve(rng_cache_size);
    for (int i = 0; i < rng_cache_size; ++i) {
        random_sizes.push_back(size_dist(generator));
    }

    std::vector<void *> setup_ptrs;
    setup_ptrs.reserve(pre_alloc_count);
    for (int i = 0; i < pre_alloc_count; ++i) {
        setup_ptrs.push_back(std::malloc(size_dist(generator)));
    }

    for (size_t i = 0; i < setup_ptrs.size(); i += 2) {
        if (setup_ptrs[i] != nullptr) {
            std::free(setup_ptrs[i]);
            setup_ptrs[i] = nullptr;
        }
    }

    std::vector<void *> hotpath_ptrs;
    hotpath_ptrs.reserve(state.max_iterations);
    std::size_t index = 0;

    for (auto _: state) {
        void *ptr = std::malloc(random_sizes[index++ & (rng_cache_size - 1)]);
        benchmark::DoNotOptimize(ptr);
        hotpath_ptrs.push_back(ptr);
    }

    for (void *p: hotpath_ptrs) {
        if (p != nullptr) std::free(p);
    }
    for (void *p: setup_ptrs) {
        if (p != nullptr) std::free(p);
    }
}


// 03: JEMalloc Performance Path
static void bm_jemalloc_allocate(benchmark::State &state) {
    const std::size_t min_size = state.range(0);
    const std::size_t max_size = state.range(1);

    std::mt19937 generator(1337);
    std::uniform_int_distribution<std::size_t> size_dist(min_size, max_size);

    std::vector<std::size_t> random_sizes;
    random_sizes.reserve(rng_cache_size);
    for (int i = 0; i < rng_cache_size; ++i) {
        random_sizes.push_back(size_dist(generator));
    }

    std::vector<void *> setup_ptrs;
    setup_ptrs.reserve(pre_alloc_count);
    for (int i = 0; i < pre_alloc_count; ++i) {
        setup_ptrs.push_back(je_malloc(size_dist(generator)));
    }

    for (size_t i = 0; i < setup_ptrs.size(); i += 2) {
        if (setup_ptrs[i] != nullptr) {
            je_free(setup_ptrs[i]);
            setup_ptrs[i] = nullptr;
        }
    }

    std::vector<void *> hotpath_ptrs;
    hotpath_ptrs.reserve(state.max_iterations);
    std::size_t index = 0;

    for (auto _: state) {
        void *ptr = je_malloc(random_sizes[index++ & (rng_cache_size - 1)]);
        benchmark::DoNotOptimize(ptr);
        hotpath_ptrs.push_back(ptr);
    }

    for (void *p: hotpath_ptrs) {
        if (p != nullptr) je_free(p);
    }
    for (void *p: setup_ptrs) {
        if (p != nullptr) je_free(p);
    }
}


//// 04: TCMalloc Performance Path
static void bm_tcmalloc_allocate(benchmark::State &state) {
    const std::size_t min_size = state.range(0);
    const std::size_t max_size = state.range(1);

    std::mt19937 generator(1337);
    std::uniform_int_distribution<std::size_t> size_dist(min_size, max_size);

    std::vector<std::size_t> random_sizes;
    random_sizes.reserve(rng_cache_size);
    for (int i = 0; i < rng_cache_size; ++i) {
        random_sizes.push_back(size_dist(generator));
    }

    std::vector<void *> setup_ptrs;
    setup_ptrs.reserve(pre_alloc_count);
    for (int i = 0; i < pre_alloc_count; ++i) {
        setup_ptrs.push_back(tc_malloc(size_dist(generator)));
    }

    for (size_t i = 0; i < setup_ptrs.size(); i += 2) {
        if (setup_ptrs[i] != nullptr) {
            tc_free(setup_ptrs[i]);
            setup_ptrs[i] = nullptr;
        }
    }

    std::vector<void *> hotpath_ptrs;
    hotpath_ptrs.reserve(state.max_iterations);
    std::size_t index = 0;

    for (auto _: state) {
        void *ptr = tc_malloc(random_sizes[index++ & (rng_cache_size - 1)]);
        benchmark::DoNotOptimize(ptr);
        hotpath_ptrs.push_back(ptr);
    }

    for (void *p: hotpath_ptrs) {
        if (p != nullptr) tc_free(p);
    }
    for (void *p: setup_ptrs) {
        if (p != nullptr) tc_free(p);
    }
}


// Micro-allocations(8 to 64 bytes)
BENCHMARK(bm_arena_allocate) -> Args( { 8, 64 }
)
->
Iterations (



200000
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_malloc_allocate) -> Args( { 8, 64 }
)
->
Iterations (



200000
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_jemalloc_allocate) -> Args( { 8, 64 }
)
->
Iterations (



200000
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_tcmalloc_allocate) -> Args( { 8, 64 }
)
->
Iterations (



200000
)
->
Unit (benchmark::kNanosecond);

// Mid-Tier allocation (256 to 4096 bytes)
BENCHMARK(bm_arena_allocate) -> Args( { 256, 4096 }
)
->
Iterations (



50000
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_malloc_allocate) -> Args( { 256, 4096 }
)
->
Iterations (



50000
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_jemalloc_allocate) -> Args( { 256, 4096 }
)
->
Iterations (



50000
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_tcmalloc_allocate) -> Args( { 256, 4096 }
)
->
Iterations (



50000
)
->
Unit (benchmark::kNanosecond);

// Heavy allocation (64KB to 1MB)
BENCHMARK(bm_arena_allocate) -> Args( { 65536, 1048576 }
)
->
Iterations (



500
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_malloc_allocate) -> Args( { 65536, 1048576 }
)
->
Iterations (



500
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_jemalloc_allocate) -> Args( { 65536, 1048576 }
)
->
Iterations (



500
)
->
Unit (benchmark::kNanosecond);
BENCHMARK(bm_tcmalloc_allocate) -> Args( { 65536, 1048576 }
)
->
Iterations (



500
)
->
Unit (benchmark::kNanosecond);

BENCHMARK_MAIN();
