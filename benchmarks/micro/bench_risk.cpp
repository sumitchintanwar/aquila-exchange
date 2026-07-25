#include <benchmark/benchmark.h>
#include <hft/risk/risk_gateway.hpp>

using namespace std;

using namespace hft::core::risk;
using namespace hft::core::ouch;

static void BM_PreTradeRisk_FullPipeline(benchmark::State& state) {
    PreTradeRiskGateway gateway;
    uint8_t client_id = 1;
    uint32_t symbol_id = 42;

    RiskProfile& profile = gateway.get_profile(client_id);
    profile.max_shares_per_order = 1000000;
    profile.max_notional_per_order = 1'000'000'000;
    profile.max_net_long_position = 1000000000;
    profile.max_net_short_position = 1000000000;
    profile.authorized_symbols[symbol_id] = true;

    // Infinite capacity for benchmark
    gateway.get_rate_limiter(client_id).configure(10000000, 1000000, 1000000);
    gateway.update_ltp(symbol_id, 500000); 

    EnterOrder order{};
    set_shares(&order, 100);
    set_price(&order, 500000);
    order.side = 'B';
    memcpy(order.token, "TOK_BENCH     ", 14);

    uint64_t tick = 1000;

    for (auto _ : state) {
        // Mutate token slightly to avoid Duplicate Detection failure
        order.token[0]++; 
        
        // Execute all 8 checks
        char result = gateway.validate_order(client_id, &order, symbol_id, tick++);
        
        benchmark::DoNotOptimize(result);
    }
    
    state.SetItemsProcessed(state.iterations());
}

BENCHMARK(BM_PreTradeRisk_FullPipeline);
BENCHMARK_MAIN();
