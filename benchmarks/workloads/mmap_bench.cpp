//
// Created by antsh04 on 6/15/26.
//
#include <benchmark/benchmark.h>
#include<core/mmap.h>
#include<vector>
#include<chrono>

struct alloc_meta {
    void* ptr;
    std::size_t size;
};



//----------===Eperiment 1 : Simulation of workload of serially increasing size===--------------
static void BM_mmap_latency(benchmark::State& state) {
    std::size_t bytes=state.range(0);
    constexpr int batch_size=64;
    std::vector<alloc_meta> active_blocks;
    active_blocks.reserve(batch_size);
    double total_manual_time_sec = 0.0;

    for (auto _ : state) {
        auto start = std::chrono::steady_clock::now();
        for (int i=0;i<batch_size;i++) {
            void* ptr=mm_arena::core::map_pages(bytes);
            benchmark::DoNotOptimize(ptr);
            active_blocks.push_back({ptr,bytes});
        }
        auto end = std::chrono::steady_clock::now();
        auto time_consumed=std::chrono::duration<double>(end-start);
        state.SetIterationTime(time_consumed.count());
        total_manual_time_sec+=time_consumed.count();

        for (alloc_meta ptr:active_blocks) {
            mm_arena::core::mun_pages(ptr.ptr, ptr.size);
        }
        active_blocks.clear();
    }

    state.SetItemsProcessed(state.iterations() * batch_size);
    auto total_items = state.iterations() * batch_size;
    state.counters["Latency/mmap(ns)"] =
     (total_manual_time_sec * 1e9) / static_cast<double>(total_items);



}
BENCHMARK(BM_mmap_latency)->RangeMultiplier(2)->Range(4, 2 * 1024 * 1024)->UseManualTime()->MinWarmUpTime(1)->Iterations(100);



//------------------------==== Experiment 2: Simulation of Random workload ===--------------------
static void BM_mmap_anonymous(benchmark::State& state) {
    constexpr int workload_size=64;
    constexpr int mask=workload_size-1;
    std::vector<std::size_t> workload(workload_size);
    double total_manual_time_sec = 0.0;

    for (size_t i=0;i<workload_size;i++) {
        if (i%10==0)
            workload[i]=2*1024*1024;
        else {
            workload[i]=4*(i%8+1);
        }
    }

    std::size_t id=0;
    std::vector<alloc_meta> active_blocks;
    active_blocks.reserve(6400);
    for (auto _ : state) {
        auto start = std::chrono::steady_clock::now();
        for (int i=0;i<workload_size;i++) {
            void* ptr=mm_arena::core::map_pages(workload[id]);
            benchmark::DoNotOptimize(ptr);
            active_blocks.push_back({ptr,workload[id]});

            id= (id+1) & mask;
        }
        auto end = std::chrono::steady_clock::now();
        auto time_consumed=std::chrono::duration<double>(end-start);
        state.SetIterationTime(time_consumed.count());
        total_manual_time_sec+=time_consumed.count();

        for (alloc_meta ptr:active_blocks) {
            mm_arena::core::mun_pages(ptr.ptr, ptr.size);
        }
        active_blocks.clear();
    }

    state.SetItemsProcessed(state.iterations() * workload_size);
    auto total_items = state.iterations() * workload_size;
    state.counters["Latency/mmap(ns)"] =
     (total_manual_time_sec * 1e9) / static_cast<double>(total_items);

}
BENCHMARK(BM_mmap_anonymous)->UseManualTime()->MinWarmUpTime(1)->Iterations(100);
BENCHMARK_MAIN();
