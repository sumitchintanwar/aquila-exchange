// benchmarks/system/bench_thread_scaling.cpp
//
// Level 2 — Thread Scaling Benchmark
//
// Measures how throughput and latency scale from 1 → 32 producer threads,
// each pushing orders into independent SPSC queues that feed a single
// consumer thread (simulating the gateway → matcher pipeline topology).
//
// For each thread count:
//   - N_ORDERS / n_threads orders produced per producer thread
//   - Consumer thread drains all queues
//   - Reports: aggregate throughput (ops/sec) and per-op latency tail stats

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/net/spsc_queue.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <hft/net/spsc_queue.hpp>
#include <atomic>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <memory>
#include <thread>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Per-thread SPSC queue entry
// ─────────────────────────────────────────────────────────────────────────────

struct alignas(64) WorkItem {
    uint64_t order_id;
    uint32_t price_index;
    uint32_t quantity;
    Side     side;
    char     pad[39];
};

using WorkQueue = SPSCRingBuffer<WorkItem, 65536>;

// ─────────────────────────────────────────────────────────────────────────────
// Run one thread-scaling tier
// ─────────────────────────────────────────────────────────────────────────────

static void run_thread_tier(size_t n_threads) {
    constexpr size_t N_ORDERS = 2'000'000;
    size_t orders_per_thread  = N_ORDERS / n_threads;
    size_t actual_total       = orders_per_thread * n_threads;

    // One SPSC queue per producer thread
    std::vector<std::unique_ptr<WorkQueue>> queues(n_threads);
    for (size_t i = 0; i < n_threads; ++i) {
        queues[i] = std::make_unique<WorkQueue>();
    }

    // Thread-isolated stats to eliminate data races and cache-line bouncing during measurement
    std::vector<LatencyStats> producer_stats;
    producer_stats.reserve(n_threads);
    for (size_t i = 0; i < n_threads; ++i) {
        producer_stats.emplace_back(orders_per_thread);
    }

    std::atomic<size_t> consumers_done{0};
    std::atomic<bool>   start_flag{false};
    std::atomic<size_t> total_produced{0};

    // Consumer thread — drains all queues round-robin
    std::thread consumer([&]() {
        while (!start_flag.load(std::memory_order_acquire))
            std::this_thread::yield();

        size_t consumed = 0;
        while (consumed < actual_total) {
            for (size_t q = 0; q < n_threads; ++q) {
                WorkItem item;
                if (queues[q]->pop(item)) {
                    // Simulate minimal processing (avoid dead-code elimination)
                    volatile uint64_t id = item.order_id;
                    (void)id;
                    ++consumed;
                }
            }
        }
    });

    // Producer threads — each pushes orders_per_thread items with thread-local timing
    std::vector<std::thread> producers;
    producers.reserve(n_threads);
    for (size_t t = 0; t < n_threads; ++t) {
        producers.emplace_back([&, t]() {
            while (!start_flag.load(std::memory_order_acquire))
                std::this_thread::yield();

            for (size_t i = 0; i < orders_per_thread; ++i) {
                WorkItem item;
                item.order_id    = t * orders_per_thread + i;
                item.price_index = 5000 + static_cast<uint32_t>(i % 1000);
                item.quantity    = 100;
                item.side        = Side::BUY;

                uint64_t t0 = now_ns();
                while (!queues[t]->push(item)) {
                    // Back-pressure: spin until there is space
                    std::this_thread::yield();
                }
                producer_stats[t].record(now_ns() - t0);
            }
            total_produced.fetch_add(orders_per_thread, std::memory_order_relaxed);
        });
    }

    // Start all threads simultaneously
    uint64_t wall_start = now_ns();
    start_flag.store(true, std::memory_order_release);

    for (auto& p : producers) p.join();
    consumer.join();
    uint64_t wall_end = now_ns();

    // Aggregate thread-isolated stats without concurrency overhead
    LatencyStats aggregate_stats(actual_total);
    for (size_t t = 0; t < n_threads; ++t) {
        aggregate_stats.merge(producer_stats[t]);
    }

    double elapsed_s = static_cast<double>(wall_end - wall_start) / 1e9;
    double tput_mops = static_cast<double>(actual_total) / elapsed_s / 1e6;

    auto rpt = aggregate_stats.compute();
    std::cout << std::left
              << std::setw(10) << n_threads
              << std::setw(14) << actual_total
              << std::fixed << std::setprecision(2)
              << std::setw(16) << tput_mops
              << std::setprecision(1)
              << std::setw(14) << rpt.p50_ns
              << std::setw(14) << rpt.p99_ns
              << rpt.p999_ns << "\n";
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Thread Scaling Benchmark  ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  Measures producer-to-consumer SPSC queue throughput vs thread count.\n\n";

    std::cout << std::left
              << std::setw(10) << "Threads"
              << std::setw(14) << "N Orders"
              << std::setw(16) << "Tput (M ops/s)"
              << std::setw(14) << "p50 (ns)"
              << std::setw(14) << "p99 (ns)"
              << "p99.9 (ns)\n";
    std::cout << std::string(82, '-') << "\n";

    for (size_t n : {1UL, 2UL, 4UL, 8UL, 16UL, 32UL}) {
        // Cap at hardware_concurrency to avoid heavy over-subscription
        if (n > std::thread::hardware_concurrency() + 2) {
            std::cout << "  threads=" << n
                      << " (skipped: exceeds logical CPU count "
                      << std::thread::hardware_concurrency() << ")\n";
            continue;
        }
        run_thread_tier(n);
    }

    return 0;
}
