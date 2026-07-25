#include <benchmark/benchmark.h>
#include <hft/utils/numa.hpp>
#include <vector>
#include <chrono>

using namespace std;

using namespace hft::core;

constexpr size_t POOL_SIZE = 1024 * 1024 * 128; // 128 MB to defeat L3 cache

static void BM_NUMA_Local_Access(benchmark::State& state) {
    // Thread is pinned to Node 0
    numa::bind_thread_to_node(0);
    
    // Allocate memory on Node 0 (Local)
    char* local_pool = (char*)numa::allocate_on_node(POOL_SIZE, 0);

    for (auto _ : state) {
        // Linear scan to force memory fetches (bypassing L1/L2)
        uint64_t sum = 0;
        for (size_t i = 0; i < POOL_SIZE; i += 64) {
            sum += local_pool[i];
            local_pool[i] = static_cast<char>(sum); // Force write to dirty the cache line
        }
        benchmark::DoNotOptimize(sum);
    }
    
    state.SetBytesProcessed(int64_t(state.iterations()) * int64_t(POOL_SIZE));
    numa::free_on_node(local_pool, POOL_SIZE);
}
BENCHMARK(BM_NUMA_Local_Access)->Unit(benchmark::kMillisecond);


static void BM_NUMA_Remote_Access(benchmark::State& state) {
    // Thread is pinned to Node 0
    numa::bind_thread_to_node(0);
    
    // Allocate memory on Node 1 (Remote)
    // On systems with only 1 NUMA node, this will likely fallback or fail.
    // For benchmark purposes, we simulate the cross-node allocation.
    char* remote_pool = nullptr;
    try {
        remote_pool = (char*)numa::allocate_on_node(POOL_SIZE, 1);
    } catch (const exception&) {
        // Fallback if Node 1 doesn't exist (e.g., standard desktop)
        remote_pool = (char*)numa::allocate_on_node(POOL_SIZE, 0);
    }

    for (auto _ : state) {
        uint64_t sum = 0;
        for (size_t i = 0; i < POOL_SIZE; i += 64) {
            sum += remote_pool[i];
            remote_pool[i] = static_cast<char>(sum);
        }
        benchmark::DoNotOptimize(sum);
    }
    
    state.SetBytesProcessed(int64_t(state.iterations()) * int64_t(POOL_SIZE));
    numa::free_on_node(remote_pool, POOL_SIZE);
}
BENCHMARK(BM_NUMA_Remote_Access)->Unit(benchmark::kMillisecond);

BENCHMARK_MAIN();
