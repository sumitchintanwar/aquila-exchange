#include <benchmark/benchmark.h>
#include <hft/utils/state_hash.hpp>
#include <vector>

using namespace std;

using namespace hft::core;

struct MockTrade {
    uint64_t symbol_id;
    uint32_t quantity;
    uint32_t price;
};

static void BM_RunningStateHash_CRC32C(benchmark::State& state) {
    StateHasher hasher;
    MockTrade trade{1, 100, 50000};

    for (auto _ : state) {
        hasher.mix(&trade, sizeof(trade));
    }
    state.SetItemsProcessed(state.iterations());
    
    // Prevent the compiler from optimizing the hash away
    benchmark::DoNotOptimize(hasher.get_hash());
}
BENCHMARK(BM_RunningStateHash_CRC32C)->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
