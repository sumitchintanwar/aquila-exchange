// benchmarks/system/bench_snapshot_detailed.cpp
//
// Level 2 — Snapshot Performance Benchmark
//
// Measures:
//   - Save latency     (p50–p99.99, mean, stddev)
//   - Restore latency  (p50–p99.99, mean, stddev)
//   - Snapshot size    (bytes on disk)
//   - Compression ratio (logical bytes / file bytes)
//
// Snapshot sizes tested:
//   1K orders (~64 KB logical), 10K orders (~640 KB), 100K orders (~6.4 MB)

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/utils/snapshot_engine.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Run snapshot benchmark for a given order count
// ─────────────────────────────────────────────────────────────────────────────

static void run_snapshot_tier(size_t n_orders, size_t n_reps) {
    const std::string save_path = "bench_snap_" + std::to_string(n_orders) + ".snap";
    std::filesystem::remove(save_path);

    // Build a book with n_orders resting orders
    OrderBookSide<10'000, Side::BUY> bid_book;
    SlabAllocator<Order, 110'000> allocator;

    for (uint32_t i = 0; i < static_cast<uint32_t>(n_orders); ++i) {
        Order* o = allocator.allocate();
        o->order_id   = i;
        o->client_id  = 1;
        o->price_index = 1000 + (i % 500);
        o->quantity   = 100;
        o->side       = Side::BUY;
        bid_book.insert(o);
    }

    double logical_bytes = static_cast<double>(n_orders) * sizeof(LogicalOrder);

    // ── Save latency ────────────────────────────────────────────────────────
    LatencyStats save_stats(n_reps);
    for (size_t r = 0; r < n_reps; ++r) {
        std::filesystem::remove(save_path);
        std::vector<LogicalOrder> logical = bid_book.extract_logical_snapshot();

        uint64_t t0 = now_ns();
        SnapshotEngine::save(save_path, 1000, 1000, logical);
        save_stats.record(now_ns() - t0);
    }

    // Snapshot file size (after the last save)
    double file_bytes = 0.0;
    if (std::filesystem::exists(save_path)) {
        file_bytes = static_cast<double>(std::filesystem::file_size(save_path));
    }
    double compression_ratio = (file_bytes > 0.0) ? logical_bytes / file_bytes : 1.0;

    // ── Restore latency ─────────────────────────────────────────────────────
    LatencyStats load_stats(n_reps);
    for (size_t r = 0; r < n_reps; ++r) {
        uint64_t t0 = now_ns();
        SnapshotData data = SnapshotEngine::load(save_path);
        load_stats.record(now_ns() - t0);
        (void)data;
    }

    // ── Report ──────────────────────────────────────────────────────────────
    auto rs = save_stats.compute();
    auto rl = load_stats.compute();

    std::cout << "\n┌─────────────────────────────────────────────────────┐\n";
    std::cout << "│  Snapshot Tier: " << n_orders << " orders\n";
    std::cout << "│  Logical size: " << std::fixed << std::setprecision(2)
              << logical_bytes / 1024.0 << " KB"
              << "   File size: " << file_bytes / 1024.0 << " KB"
              << "   Compression: " << std::setprecision(2)
              << compression_ratio << "x\n";
    std::cout << "├─────────────────────────────────────────────────────┤\n";
    std::cout << "│  SAVE  p50=" << std::setprecision(3) << rs.p50_ns / 1e6 << "ms"
              << "  p99="  << rs.p99_ns  / 1e6 << "ms"
              << "  p99.9=" << rs.p999_ns / 1e6 << "ms"
              << "  mean=" << rs.mean_ns / 1e6 << "ms\n";
    std::cout << "│  LOAD  p50=" << rl.p50_ns / 1e6 << "ms"
              << "  p99="  << rl.p99_ns  / 1e6 << "ms"
              << "  p99.9=" << rl.p999_ns / 1e6 << "ms"
              << "  mean=" << rl.mean_ns / 1e6 << "ms\n";
    std::cout << "└─────────────────────────────────────────────────────┘\n";

    std::filesystem::remove(save_path);
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Snapshot Benchmark        ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  Measures save/restore latency, file size, compression ratio.\n";

    // (n_orders, n_reps)
    run_snapshot_tier(1'000,   200);
    run_snapshot_tier(10'000,  50);
    run_snapshot_tier(100'000, 10);

    return 0;
}
