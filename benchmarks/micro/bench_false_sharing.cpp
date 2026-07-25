#include <benchmark/benchmark.h>
#include <atomic>
#include <thread>
#include <vector>

using namespace std;

// 1. The Padded Queue (Immune to False Sharing)
struct PaddedQueue {
    alignas(64) atomic<size_t> head{0};
    char pad[128]; // Hardware Interference Padding
    alignas(64) atomic<size_t> tail{0};
};

// 2. The Unpadded Queue (Vulnerable to False Sharing)
struct UnpaddedQueue {
    alignas(64) atomic<size_t> head{0};
    // No padding! Head and Tail are immediately adjacent on the same cache line.
    alignas(64) atomic<size_t> tail{0}; 
};

constexpr size_t ITERATIONS = 1000000;

template <typename QueueType>
static void BM_Queue_PingPong(benchmark::State& state) {
    QueueType queue;

    for (auto _ : state) {
        queue.head.store(0, memory_order_relaxed);
        queue.tail.store(0, memory_order_relaxed);
        
        atomic<bool> start_flag{false};

        // Consumer Thread (Writes to Tail)
        thread consumer([&]() {
            while (!start_flag.load(memory_order_acquire)) {}
            for (size_t i = 0; i < ITERATIONS; ++i) {
                // Read Head, Write Tail
                size_t current_head = queue.head.load(memory_order_relaxed);
                queue.tail.store(current_head + 1, memory_order_release);
            }
        });

        // Producer Thread (Writes to Head)
        start_flag.store(true, memory_order_release);
        state.ResumeTiming();
        
        for (size_t i = 0; i < ITERATIONS; ++i) {
            // Read Tail, Write Head
            size_t current_tail = queue.tail.load(memory_order_relaxed);
            queue.head.store(current_tail + 1, memory_order_release);
        }

        consumer.join();
        state.PauseTiming();
    }
    state.SetItemsProcessed(int64_t(state.iterations()) * int64_t(ITERATIONS));
}

// Register both versions to mathematically demonstrate the MESI latency penalty
BENCHMARK_TEMPLATE(BM_Queue_PingPong, UnpaddedQueue)->Unit(benchmark::kMicrosecond);
BENCHMARK_TEMPLATE(BM_Queue_PingPong, PaddedQueue)->Unit(benchmark::kMicrosecond);

BENCHMARK_MAIN();
