#include <benchmark/benchmark.h>
#include <hft/utils/fixture.hpp>
#include <hft/utils/allocator.hpp>

using namespace std;

namespace hft::performance {

class AllocatorBench : public Microbenchmark<AllocatorBench> {
public:
    core::SlabAllocator* allocator;

    void DoSetUp(const benchmark::State& state) {
        allocator = new core::SlabAllocator();
    }
    
    void DoTearDown(const benchmark::State& state) {
        delete allocator;
    }
};

BENCHMARK_DEFINE_F(AllocatorBench, AllocateDeallocate)(benchmark::State& state) {
    // Warm up the caches
    for (int i=0; i<100; ++i) {
        auto* o = allocator->allocate();
        benchmark::DoNotOptimize(o);
        allocator->deallocate(o);
    }
    
    for (auto _ : state) {
        auto* o = allocator->allocate();
        benchmark::DoNotOptimize(o);
        allocator->deallocate(o);
        // Force the compiler to not reorder the operations
        benchmark::ClobberMemory();
    }
}

BENCHMARK_REGISTER_F(AllocatorBench, AllocateDeallocate)
    ->Unit(benchmark::kNanosecond)
    ->Iterations(10'000'000);

} // namespace hft::performance
