#include <benchmark/benchmark.h>
#include <hft/utils/fixture.hpp>
#include <hft/simulator/workload.hpp>
#include <hft/matcher/order_book.hpp>

using namespace std;

namespace hft::performance {

class OrderBookBench : public Macrobenchmark<OrderBookBench> {
public:
    core::OrderBook* book;
    vector<BenchOperation> workload;

    void DoSetUp(const benchmark::State& state) {
        book = new core::OrderBook();
        // Deterministic PRNG pre-generation
        workload = ConfigurableWorkload::generate_poisson_burst(1337, 100'000);
    }
    
    void DoTearDown(const benchmark::State& state) {
        delete book;
    }
};

BENCHMARK_DEFINE_F(OrderBookBench, MatchingEngineLatency)(benchmark::State& state) {
    size_t idx = 0;
    for (auto _ : state) {
        const auto& op = workload[idx];
        
        if (op.is_cancel) {
            book->cancel(op.id);
        } else {
            book->process(op.id, op.px, op.qty, op.side);
        }
        
        idx++;
        if (idx >= workload.size()) {
            idx = 0; // Wrap around for massive iteration counts
        }
        
        benchmark::ClobberMemory();
    }
}

BENCHMARK_REGISTER_F(OrderBookBench, MatchingEngineLatency)
    ->Unit(benchmark::kNanosecond)
    ->Iterations(100'000);

} // namespace hft::performance
