//
// Created by antsh04 on 7/2/26.
//
#include <benchmark/benchmark.h>
#include<core/arena.h>
#include<vector>
#include<iostream>
#include<random>
#include<cstring>


extern "C" {
void *je_malloc(size_t size);

void je_free(void *ptr);

void *tc_malloc(size_t size);

void tc_free(void *ptr);
}

constexpr std::size_t arena_siz = 512 * 1024 * 1024;
using mm_arena::core::arena_manager;

class SingleThread_env {
public:
    arena_manager arena;

    SingleThread_env() {
        arena.arena_init(arena_siz);
    }
};


inline void memory_verify(void *ptr, std::size_t size) {
    if (ptr) {
        std::memset(ptr, 0xF, size);
    }
}


static void BM_CUSTOM_ALLOCATOR(benchmark::State &state) {
    static SingleThread_env env;
    auto &seg = env.arena.get_seg();
    std::mt19937 rng(1337);
    std::uniform_int_distribution<std::size_t> dist(8, 2048);
    std::vector<std::size_t> local_sizes;
    local_sizes.reserve(500000);
    for (int i = 0; i < 500000; i++) {
        local_sizes.push_back(dist(rng));
    }

    std::vector<void *> local_allocated;
    local_allocated.reserve(state.max_iterations);
    std::size_t i = 0;

    std::size_t area_allocated = 0;
    for (auto _: state) {
        std::size_t sz = local_sizes[i];
        void *ptr = seg.allocate(sz);
        memory_verify(ptr, sz);
        i++;

        local_allocated.push_back(ptr);
    }

    for (auto p: local_allocated) {
        (void) seg.deallocate(p);
    }
}

BENCHMARK(BM_CUSTOM_ALLOCATOR)->Iterations(500000)->MinWarmUpTime(1)->UseRealTime();
//
// static void BM_MALLOC(benchmark::State &state) {
//     static SingleThread_env env;
//     auto &seg = env.arena.get_seg();
//     std::mt19937 rng(1337);
//     std::uniform_int_distribution<std::size_t> dist(8, 2048);
//     std::vector<std::size_t> local_sizes;
//
//     for (int i = 0; i < 50000; i++) {
//         local_sizes.push_back(dist(rng));
//     }
//
//     std::vector<void *> local_allocated;
//     local_allocated.reserve(state.max_iterations);
//     std::size_t i = 0;
//
//     for (auto _: state) {
//         void *ptr = std::malloc(local_sizes[i]);
//         memory_verify(ptr, local_sizes[i]);
//         i++;
//
//         local_allocated.push_back(ptr);
//     }
//     for (auto p: local_allocated) {
//         std::free(p);
//     }
// }

//
// BENCHMARK(BM_MALLOC)->Iterations(50000)->MinWarmUpTime(1)->UseRealTime();
//
// static void BM_JEMALLOC(benchmark::State &state) {
//     static SingleThread_env env;
//     auto &seg = env.arena.get_seg();
//     std::mt19937 rng(1337);
//     std::uniform_int_distribution<std::size_t> dist(8, 2048);
//     std::vector<std::size_t> local_sizes;
//
//     for (int i = 0; i < 50000; i++) {
//         local_sizes.push_back(dist(rng));
//     }
//
//     std::vector<void *> local_allocated;
//     local_allocated.reserve(state.max_iterations);
//     std::size_t i = 0;
//
//     for (auto _: state) {
//         void *ptr = je_malloc(local_sizes[i]);
//         memory_verify(ptr, local_sizes[i]);
//         i++;
//
//         local_allocated.push_back(ptr);
//     }
//     for (auto p: local_allocated) {
//         je_free(p);
//     }
// }
//
// BENCHMARK(BM_JEMALLOC)->Iterations(50000)->MinWarmUpTime(1)->UseRealTime();
//
// static void BM_TCMALLOC(benchmark::State &state) {
//     static SingleThread_env env;
//     auto &seg = env.arena.get_seg();
//     std::mt19937 rng(1337);
//     std::uniform_int_distribution<std::size_t> dist(8, 2048);
//     std::vector<std::size_t> local_sizes;
//
//     for (int i = 0; i < 50000; i++) {
//         local_sizes.push_back(dist(rng));
//     }
//
//     std::vector<void *> local_allocated;
//     local_allocated.reserve(state.max_iterations);
//     std::size_t i = 0;
//
//     for (auto _: state) {
//         void *ptr = tc_malloc(local_sizes[i]);
//         memory_verify(ptr, local_sizes[i]);
//         i++;
//
//         local_allocated.push_back(ptr);
//     }
//     for (auto p: local_allocated) {
//         tc_free(p);
//     }
// }
//
// BENCHMARK(BM_TCMALLOC)->Iterations(50000)->MinWarmUpTime(1)->UseRealTime();

BENCHMARK_MAIN();
