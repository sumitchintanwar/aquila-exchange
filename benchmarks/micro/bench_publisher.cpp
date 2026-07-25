#include <benchmark/benchmark.h>
#include <hft/utils/publisher.hpp>

using namespace std;

using namespace hft::core::itch;

static void BM_Publisher_MTU_Batching(benchmark::State& state) {
    int transmit_count = 0;
    auto mock_nic = [&](const uint8_t*, size_t) { transmit_count++; };
    
    MarketDataPublisher publisher(mock_nic);

    for (auto _ : state) {
        // Publish a stream of executions. 
        // The publisher will automatically batch them and flush when it hits MTU limit.
        publisher.publish_execute_order(1000555, 100, 99999);
    }
    
    // Force final flush
    publisher.flush();
    
    state.SetItemsProcessed(state.iterations());
    state.SetBytesProcessed(state.iterations() * sizeof(ExecuteOrder));
}

BENCHMARK(BM_Publisher_MTU_Batching);
BENCHMARK_MAIN();
