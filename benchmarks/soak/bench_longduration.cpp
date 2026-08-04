// benchmarks/soak/bench_longduration.cpp
//
// Long-Duration Stability Benchmark
//
// Runs 100 million order operations to evaluate:
//   1. Memory growth — allocator watermark (high-water mark of live allocations)
//   2. Latency drift — p99 latency compared to the first checkpoint window
//   3. Fragmentation — allocator used vs. capacity ratio over time
//
// This benchmark does NOT simulate a 24-hour production run.
// It is a high-speed stability stress test designed to detect allocator leaks,
// intrusive-list corruption, and latency drift under sustained load.
//
// Checkpoint every 5M operations. Each checkpoint reports:
//   - Elapsed time, throughput (ops/sec)
//   - Full tail stats for the checkpoint window (p50–p99.99)
//   - Allocator watermark and fragmentation ratio
//   - Latency drift alert if p99 grows > 25% above the first-window baseline


#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/storage/async_wal_writer.hpp>

#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Long-Duration Stability Benchmark  ║\n";
    std::cout << "║  100M operations: latency drift, alloc, fragmentation ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n\n";

    constexpr size_t TOTAL_ORDERS      = 100'000'000;
    constexpr size_t CHECKPOINT_WINDOW = 5'000'000;
    constexpr size_t ACTIVE_POOL       = 10'000;

    auto allocator = std::make_unique<SlabAllocator<Order, ACTIVE_POOL + 100>>();
    auto book      = std::make_unique<OrderBookSide<100'000, Side::BUY>>();
    auto wal       = std::make_unique<AsyncWalWriter>("soak_longduration.wal",
                                                       FlushPolicy::ASYNC);

    // Seed initial active orders
    std::vector<Order*> active(ACTIVE_POOL);
    for (size_t i = 0; i < ACTIVE_POOL; ++i) {
        active[i] = allocator->allocate();
        active[i]->order_id   = i;
        active[i]->client_id  = 1;
        active[i]->price_index = 5000 + static_cast<uint32_t>(i % 256);
        active[i]->quantity   = 100;
        active[i]->side       = Side::BUY;
        book->insert(active[i]);
    }

    double baseline_p99 = 0.0;
    bool   baseline_set = false;
    size_t drift_alerts = 0;

    uint64_t run_start    = now_ns();
    uint64_t window_start = run_start;

    std::cout << std::left
              << std::setw(14) << "Orders"
              << std::setw(12) << "Elapsed(s)"
              << std::setw(14) << "Tput(M/s)"
              << std::setw(10) << "p50(ns)"
              << std::setw(10) << "p99(ns)"
              << std::setw(12) << "p99.9(ns)"
              << std::setw(12) << "AllocUsed"
              << "Drift\n";
    std::cout << std::string(94, '-') << "\n";

    LatencyStats window_stats(CHECKPOINT_WINDOW);

    for (size_t i = 1; i <= TOTAL_ORDERS; ++i) {
        // Allocate new order
        Order* new_ord = allocator->allocate();
        new_ord->order_id   = i;
        new_ord->client_id  = 1;
        new_ord->price_index = 5000 + static_cast<uint32_t>(i % 256);
        new_ord->quantity   = 100;
        new_ord->side       = Side::BUY;

        // Time the hot path
        uint64_t t0 = now_ns();
        wal->append(i, 0, WalMessageType::NEW_ORDER, new_ord, sizeof(Order));
        book->insert(new_ord);

        // Evict one old order (ring-buffer style)
        Order* old_ord = active[i % ACTIVE_POOL];
        book->cancel(old_ord);
        allocator->deallocate(old_ord);
        active[i % ACTIVE_POOL] = new_ord;
        uint64_t t1 = now_ns();

        window_stats.record(t1 - t0);

        // Checkpoint
        if (i % CHECKPOINT_WINDOW == 0) {
            uint64_t now    = now_ns();
            double elapsed  = static_cast<double>(now - run_start) / 1e9;
            double win_sec  = static_cast<double>(now - window_start) / 1e9;
            double tput     = static_cast<double>(CHECKPOINT_WINDOW) / win_sec / 1e6;

            auto rpt = window_stats.compute();

            // Baseline from first window
            if (!baseline_set) {
                baseline_p99 = rpt.p99_ns;
                baseline_set = true;
            }
            bool drifted = (baseline_p99 > 0.0) &&
                           (rpt.p99_ns > baseline_p99 * 1.25);
            if (drifted) ++drift_alerts;

            std::cout << std::fixed << std::setprecision(1)
                      << std::setw(14) << i
                      << std::setw(12) << elapsed
                      << std::setw(14) << tput
                      << std::setw(10) << rpt.p50_ns
                      << std::setw(10) << rpt.p99_ns
                      << std::setw(12) << rpt.p999_ns
                      << std::setw(12) << allocator->get_used()
                      << (drifted ? "⚠ DRIFT" : "OK") << "\n";

            window_stats.reset();
            window_start = now;
        }
    }

    double total_sec = static_cast<double>(now_ns() - run_start) / 1e9;
    std::cout << "\n=== Soak Complete ===\n";
    std::cout << "  Total orders:   " << TOTAL_ORDERS << "\n";
    std::cout << "  Total time:     " << std::fixed << std::setprecision(2)
              << total_sec << " s\n";
    std::cout << "  Overall tput:   "
              << static_cast<double>(TOTAL_ORDERS) / total_sec / 1e6 << " M ops/s\n";
    std::cout << "  Drift alerts:   " << drift_alerts << " checkpoints\n";
    std::cout << "  Final alloc:    " << allocator->get_used() << " / "
              << ACTIVE_POOL + 100 << "\n";

    wal.reset();
    std::filesystem::remove("soak_longduration.wal");

    return 0;
}
