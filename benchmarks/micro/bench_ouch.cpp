#include <benchmark/benchmark.h>
#include <hft/protocol/ouch_format.hpp>
#include <hft/protocol/ouch_validator.hpp>

using namespace std;

using namespace hft::core::ouch;

static void BM_Ouch_Validation(benchmark::State& state) {
    EnterOrder order{};
    set_shares(&order, 100);
    set_price(&order, 50000);
    order.side = 'B';
    
    for (auto _ : state) {
        auto result = OuchValidator::validate_enter_order(&order);
        benchmark::DoNotOptimize(result);
    }
}

BENCHMARK(BM_Ouch_Validation);
BENCHMARK_MAIN();
