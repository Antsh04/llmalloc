//
// Created by antsh04 on 6/15/26.
//
#include <benchmark/benchmark.h>
#include<core/mmap.h>

static void BM_mmap_latency(benchmark::State& state) {
    size_t size = state.range(0);
    for (auto _ : state) {
        void* ptr=mm_arena::core::map_pages(size);

        benchmark::DoNotOptimize(ptr);
        *static_cast<char*>(ptr)='a';

        mm_arena::core::mun_pages(ptr,size);
    }
}
BENCHMARK(BM_mmap_latency)->RangeMultiplier(2)->Range(4096,16*1024*1024);
BENCHMARK_MAIN();
