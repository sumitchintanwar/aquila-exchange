#include <benchmark/benchmark.h>
#include <hft/utils/spin_strategy.hpp>
#include <atomic>
#include <thread>
#include <vector>

using namespace std;

using namespace hft::core;

// Simulates a Producer thread sending a message to a Consumer thread across CPU cores
static void BM_Spin_Strategy(benchmark::State& state, SpinPolicy policy) {
    atomic<bool> ready{false};
    
    for (auto _ : state) {
        ready.store(false, memory_order_relaxed);
        
        // Background Producer Thread
        // Simulates network IO delay (e.g. 10 microseconds) before data arrives
        thread producer([&ready]() {
            // Hardcoded micro-delay without yielding (simulate network flight time)
            for(volatile int i = 0; i < 50000; ++i) {} 
            ready.store(true, memory_order_release);
        });

        // Foreground Consumer Thread (Our Strategy under test)
        AdaptiveSpinner spinner(policy);
        
        // Start timing the spin latency
        state.ResumeTiming();
        
        while (!ready.load(memory_order_acquire)) {
            spinner.spin();
        }
        
        state.PauseTiming();
        producer.join();
    }
}

// 1. The Hot Path (100% CPU, Minimum Latency)
static void BM_Spin_HotPath(benchmark::State& state) {
    BM_Spin_Strategy(state, SpinPolicy::HOT_PATH);
}
BENCHMARK(BM_Spin_HotPath)->Unit(benchmark::kMicrosecond);

// 2. Exponential Backoff (100% CPU, Reduces Memory Bus Contention)
static void BM_Spin_Backoff(benchmark::State& state) {
    BM_Spin_Strategy(state, SpinPolicy::EXPONENTIAL_BACKOFF);
}
BENCHMARK(BM_Spin_Backoff)->Unit(benchmark::kMicrosecond);

// 3. Hybrid Yield (~0% CPU, Catastrophic OS Context Switch Latency)
static void BM_Spin_HybridYield(benchmark::State& state) {
    // Threshold = 0, force an immediate OS yield to demonstrate the latency penalty
    BM_Spin_Strategy(state, SpinPolicy::HYBRID_YIELD);
}
BENCHMARK(BM_Spin_HybridYield)->Unit(benchmark::kMicrosecond);

BENCHMARK_MAIN();
