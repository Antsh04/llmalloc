#include <benchmark/benchmark.h>
#include <core/arena.h>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <random>
#include <vector>

extern "C" {
void *je_malloc(size_t size);
void je_free(void *ptr);
void *tc_malloc(size_t size);
void tc_free(void *ptr);
}

namespace {
    constexpr std::size_t kRingSize = 8192; // Power of 2 for bitwise masking

    double current_rss_mib() {
        std::ifstream statm("/proc/self/statm");
        std::size_t total_pages = 0;
        std::size_t rss_pages = 0;
        if (statm >> total_pages >> rss_pages) {
            return static_cast<double>(rss_pages * 4096ULL) / (1024.0 * 1024.0);
        }
        return 0.0;
    }

    std::vector<std::size_t> make_sizes(std::size_t min_sz, std::size_t max_sz, std::size_t count) {
        std::mt19937 rng(1337);
        std::uniform_int_distribution<std::size_t> dist(min_sz, max_sz);
        std::vector<std::size_t> sizes;
        sizes.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            sizes.push_back(dist(rng));
        }
        return sizes;
    }

    std::vector<std::size_t> make_mixed_sizes(std::size_t count) {
        std::mt19937 rng(4242);
        std::uniform_int_distribution<int> pct(0, 99);
        std::uniform_int_distribution<std::size_t> small_dist(8, 2048);
        std::uniform_int_distribution<std::size_t> med_dist(2049, 16384);
        std::vector<std::size_t> sizes;
        sizes.reserve(count);
        for (std::size_t i = 0; i < count; ++i) {
            sizes.push_back(pct(rng) < 90 ? small_dist(rng) : med_dist(rng));
        }
        return sizes;
    }

    template <typename AllocFn, typename FreeFn>
    void run_churn_benchmark(benchmark::State &state,
                             const std::vector<std::size_t> &sizes,
                             AllocFn &&alloc_fn,
                             FreeFn &&free_fn) {
        std::vector<void *> ring(kRingSize, nullptr);
        for (std::size_t i = 0; i < kRingSize; ++i) {
            ring[i] = alloc_fn(sizes[i]);
            if (ring[i]) {
                *static_cast<volatile std::uint8_t *>(ring[i]) = 1;
            }
        }

        std::size_t idx = 0;
        for (auto _ : state) {
            const std::size_t slot = idx & (kRingSize - 1);
            free_fn(ring[slot]);
            void *p = alloc_fn(sizes[idx & (kRingSize - 1)]);
            benchmark::DoNotOptimize(p);
            ring[slot] = p;
            ++idx;
        }

        state.counters["rss_mib"] = current_rss_mib();
        for (void *p : ring) {
            if (p) {
                free_fn(p);
            }
        }
    }
} // namespace

// ============================================================================
// 1. Steady-State Small Churn (8B - 2048B)
// ============================================================================
static void BM_LLMALLOC_SmallChurn(benchmark::State &state) {
    mm_arena::core::arena_manager arena;
    arena.arena_init();
    auto &seg = arena.get_seg();
    const auto sizes = make_sizes(8, 2048, kRingSize);
    run_churn_benchmark(
        state, sizes,
        [&](std::size_t sz) { return seg.allocate(sz); },
        [&](void *p) { (void)seg.deallocate(p); });
}

static void BM_GLIBC_SmallChurn(benchmark::State &state) {
    const auto sizes = make_sizes(8, 2048, kRingSize);
    run_churn_benchmark(
        state, sizes,
        [](std::size_t sz) { return std::malloc(sz); },
        [](void *p) { std::free(p); });
}

static void BM_JEMALLOC_SmallChurn(benchmark::State &state) {
    const auto sizes = make_sizes(8, 2048, kRingSize);
    run_churn_benchmark(
        state, sizes,
        [](std::size_t sz) { return je_malloc(sz); },
        [](void *p) { je_free(p); });
}

static void BM_TCMALLOC_SmallChurn(benchmark::State &state) {
    const auto sizes = make_sizes(8, 2048, kRingSize);
    run_churn_benchmark(
        state, sizes,
        [](std::size_t sz) { return tc_malloc(sz); },
        [](void *p) { tc_free(p); });
}

BENCHMARK(BM_LLMALLOC_SmallChurn)->Unit(benchmark::kNanosecond);
BENCHMARK(BM_GLIBC_SmallChurn)->Unit(benchmark::kNanosecond);
BENCHMARK(BM_JEMALLOC_SmallChurn)->Unit(benchmark::kNanosecond);
BENCHMARK(BM_TCMALLOC_SmallChurn)->Unit(benchmark::kNanosecond);

// ============================================================================
// 2. Mixed Small + Medium/Large Churn (90% 8B-2KB, 10% 2KB-16KB)
// ============================================================================
static void BM_LLMALLOC_MixedChurn(benchmark::State &state) {
    mm_arena::core::arena_manager arena;
    arena.arena_init();
    auto &seg = arena.get_seg();
    const auto sizes = make_mixed_sizes(kRingSize);
    run_churn_benchmark(
        state, sizes,
        [&](std::size_t sz) { return seg.allocate(sz); },
        [&](void *p) { (void)seg.deallocate(p); });
}

static void BM_GLIBC_MixedChurn(benchmark::State &state) {
    const auto sizes = make_mixed_sizes(kRingSize);
    run_churn_benchmark(
        state, sizes,
        [](std::size_t sz) { return std::malloc(sz); },
        [](void *p) { std::free(p); });
}

static void BM_JEMALLOC_MixedChurn(benchmark::State &state) {
    const auto sizes = make_mixed_sizes(kRingSize);
    run_churn_benchmark(
        state, sizes,
        [](std::size_t sz) { return je_malloc(sz); },
        [](void *p) { je_free(p); });
}

static void BM_TCMALLOC_MixedChurn(benchmark::State &state) {
    const auto sizes = make_mixed_sizes(kRingSize);
    run_churn_benchmark(
        state, sizes,
        [](std::size_t sz) { return tc_malloc(sz); },
        [](void *p) { tc_free(p); });
}

BENCHMARK(BM_LLMALLOC_MixedChurn)->Unit(benchmark::kNanosecond);
BENCHMARK(BM_GLIBC_MixedChurn)->Unit(benchmark::kNanosecond);
BENCHMARK(BM_JEMALLOC_MixedChurn)->Unit(benchmark::kNanosecond);
BENCHMARK(BM_TCMALLOC_MixedChurn)->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
