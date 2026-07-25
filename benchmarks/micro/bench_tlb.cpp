#include <benchmark/benchmark.h>
#include <hft/utils/numa.hpp>
#include <vector>
#include <chrono>
#include <random>

using namespace std;

using namespace hft::core;

constexpr size_t POOL_SIZE = 1024 * 1024 * 256; // 256 MB pool
constexpr size_t STRIDE = 4096; // Jump by 4KB to mathematically force a new page fetch every time
constexpr size_t NUM_ACCESSES = POOL_SIZE / STRIDE;

// Global random indices to prevent branch prediction and hardware prefetcher 
// from hiding the TLB miss latency.
vector<size_t> random_indices;

static void SetupRandomIndices() {
    if (!random_indices.empty()) return;
    random_indices.resize(NUM_ACCESSES);
    for (size_t i = 0; i < NUM_ACCESSES; ++i) {
        random_indices[i] = i * STRIDE;
    }
    
    // Shuffle to destroy spatial locality and hardware prefetching
    mt19937 gen(42);
    for (size_t i = NUM_ACCESSES - 1; i > 0; --i) {
        uniform_int_distribution<size_t> d(0, i);
        swap(random_indices[i], random_indices[d(gen)]);
    }
}

static void BM_TLB_Thrash(benchmark::State& state, numa::HugePagePolicy policy) {
    SetupRandomIndices();
    
    // Pin to Node 0 for baseline deterministic testing
    numa::bind_thread_to_node(0);
    
    char* pool = nullptr;
    try {
        pool = (char*)numa::allocate_on_node(POOL_SIZE, 0, policy);
    } catch (const exception&) {
        state.SkipWithError("Failed to allocate memory with the requested HugePage policy. OS may not support it.");
        return;
    }

    // Pre-fault the memory so page faults don't corrupt the TLB read benchmark
    for (size_t i = 0; i < POOL_SIZE; i += 4096) {
        pool[i] = 1;
    }

    for (auto _ : state) {
        uint64_t sum = 0;
        // Randomly jump 4KB at a time across a 256MB space.
        // A standard 4KB page TLB only holds 64 entries (256KB total).
        // This loop forces ~65,536 guaranteed TLB misses per iteration if 4KB pages are used.
        for (size_t idx : random_indices) {
            sum += pool[idx];
            pool[idx] = static_cast<char>(sum); // dirty the cache line
        }
        benchmark::DoNotOptimize(sum);
    }
    
    state.SetBytesProcessed(int64_t(state.iterations()) * int64_t(NUM_ACCESSES));
    numa::free_on_node(pool, POOL_SIZE);
}

static void BM_TLB_4KB_Pages(benchmark::State& state) {
    BM_TLB_Thrash(state, numa::HugePagePolicy::NONE);
}
BENCHMARK(BM_TLB_4KB_Pages)->Unit(benchmark::kMillisecond);

static void BM_TLB_Transparent_Huge_Pages(benchmark::State& state) {
    BM_TLB_Thrash(state, numa::HugePagePolicy::TRANSPARENT);
}
BENCHMARK(BM_TLB_Transparent_Huge_Pages)->Unit(benchmark::kMillisecond);

static void BM_TLB_Explicit_2MB_Pages(benchmark::State& state) {
    BM_TLB_Thrash(state, numa::HugePagePolicy::EXPLICIT_2MB);
}
BENCHMARK(BM_TLB_Explicit_2MB_Pages)->Unit(benchmark::kMillisecond);

static void BM_TLB_Explicit_1GB_Pages(benchmark::State& state) {
    BM_TLB_Thrash(state, numa::HugePagePolicy::EXPLICIT_1GB);
}
BENCHMARK(BM_TLB_Explicit_1GB_Pages)->Unit(benchmark::kMillisecond);

BENCHMARK_MAIN();
