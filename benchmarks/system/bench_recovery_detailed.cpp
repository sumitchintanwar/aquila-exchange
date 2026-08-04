// benchmarks/system/bench_recovery_detailed.cpp
//
// Level 2 — Recovery Performance Benchmark
//
// Measures four recovery scenarios with full tail statistics:
//
//   1. Cold Start   — WAL replay from scratch (no OS page cache).
//                     Simulated by writing a fresh WAL and immediately replaying.
//   2. Warm Start   — WAL replay when data is page-cached (repeat replay).
//   3. Snapshot Restore — Reload from a snapshot file.
//   4. WAL Replay   — Replay time as a function of WAL length (events/sec, ms).
//
// All timing is measured with the LatencyStats utility (p50–p99.99).
// No "expected" or "projected" values — only measured results.

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/storage/wal_writer.hpp>
#include <hft/storage/wal_replayer.hpp>
#include <hft/storage/wal_format.hpp>
#include <hft/utils/snapshot_engine.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <chrono>
#include <filesystem>
#include <iomanip>
#include <fcntl.h>
#include <unistd.h>
#include <iostream>
#include <memory>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Payload for WAL entries
// ─────────────────────────────────────────────────────────────────────────────
struct alignas(64) RecovPayload {
    uint64_t order_id;
    uint32_t price;
    uint32_t quantity;
    char     pad[48];
};

// ─────────────────────────────────────────────────────────────────────────────
// Write N entries to a WAL file
// ─────────────────────────────────────────────────────────────────────────────
static void write_wal(const std::string& path, size_t n_entries) {
    std::filesystem::remove(path);
    WalWriter writer(path, FlushPolicy::ASYNC);
    RecovPayload p{};
    for (size_t i = 0; i < n_entries; ++i) {
        p.order_id = i;
        p.price    = 500'000;
        p.quantity = 100;
        writer.append(i + 1, 0, WalMessageType::NEW_ORDER, &p, sizeof(p));
    }
    // Ensure data is flushed to OS buffer
    writer.flush();
}

// ─────────────────────────────────────────────────────────────────────────────
// Replay a WAL file and return elapsed nanoseconds
// ─────────────────────────────────────────────────────────────────────────────
static uint64_t replay_wal(const std::string& path, size_t& events_out, bool evict_cache = true) {
    events_out = 0;

    // Evict from OS Page Cache only for cold start benchmarks
    if (evict_cache) {
        int fd = open(path.c_str(), O_RDONLY);
        if (fd >= 0) {
            posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
            close(fd);
        }
    }

    uint64_t t0 = now_ns();
    WalReplayer replayer(path);
    auto entries = replayer.replay();
    events_out = entries.size();
    return now_ns() - t0;
}

// ─────────────────────────────────────────────────────────────────────────────
// 1 & 2. Cold start vs Warm start
// ─────────────────────────────────────────────────────────────────────────────
static void bench_cold_vs_warm() {
    constexpr size_t N_ENTRIES = 500'000;
    const std::string path = "bench_recov_wal.wal";

    // Write the WAL
    write_wal(path, N_ENTRIES);

    // Cold start — one shot immediately after write with page cache eviction
    {
        size_t events = 0;
        uint64_t elapsed = replay_wal(path, events, true);
        double elapsed_s  = static_cast<double>(elapsed) / 1e9;
        double evps       = static_cast<double>(events) / elapsed_s;

        std::cout << "\n=== Cold Start Recovery (" << N_ENTRIES << " WAL entries) ===\n";
        std::cout << "  Elapsed:    " << std::fixed << std::setprecision(3) << elapsed_s << " s\n";
        std::cout << "  Events:     " << events << "\n";
        std::cout << "  Throughput: " << std::setprecision(2) << evps / 1e6 << " M events/sec\n";
        std::cout << "  Latency/ev: " << std::setprecision(1)
                  << static_cast<double>(elapsed) / static_cast<double>(events) << " ns\n";
    }

    // Warm start — repeated replays with warm OS page cache (no evictions)
    constexpr size_t WARM_REPS = 10;
    LatencyStats warm_stats(WARM_REPS);
    size_t events = 0;
    for (size_t r = 0; r < WARM_REPS; ++r) {
        warm_stats.record(replay_wal(path, events, false));
    }
    std::cout << "\n=== Warm Start Recovery (" << WARM_REPS << " reps, "
              << N_ENTRIES << " entries each) ===\n";
    warm_stats.print_report("Warm WAL Replay Latency");

    std::filesystem::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// 3. Snapshot restore
// ─────────────────────────────────────────────────────────────────────────────
static void bench_snapshot_restore() {
    constexpr size_t N_ORDERS = 50'000;
    const std::string path = "bench_recov_snap.snap";
    std::filesystem::remove(path);

    // Build and save a snapshot
    {
        OrderBookSide<10'000, Side::BUY> book;
        SlabAllocator<Order, 60'000>     alloc;
        for (uint32_t i = 0; i < N_ORDERS; ++i) {
            Order* o = alloc.allocate();
            o->order_id = i; o->client_id = 1;
            o->price_index = 1000 + (i % 500);
            o->quantity = 100; o->side = Side::BUY;
            book.insert(o);
        }
        auto logical = book.extract_logical_snapshot();
        SnapshotEngine::save(path, 1000, 1000, logical);
    }

    // Measure restore
    constexpr size_t REPS = 20;
    LatencyStats stats(REPS);
    for (size_t r = 0; r < REPS; ++r) {
        uint64_t t0 = now_ns();
        SnapshotData data = SnapshotEngine::load(path);
        stats.record(now_ns() - t0);
        (void)data;
    }
    stats.print_report("Snapshot Restore Latency (" + std::to_string(N_ORDERS) + " orders)");
    std::filesystem::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// 4. WAL replay throughput at multiple WAL sizes
// ─────────────────────────────────────────────────────────────────────────────
static void bench_wal_replay_scaling() {
    std::cout << "\n=== WAL Replay Throughput Scaling ===\n";
    std::cout << std::left
              << std::setw(16) << "WAL Entries"
              << std::setw(16) << "File Size"
              << std::setw(20) << "M events/sec"
              << "ns/event\n";
    std::cout << std::string(68, '-') << "\n";

    for (size_t n : {10'000UL, 100'000UL, 500'000UL, 1'000'000UL}) {
        const std::string path = "bench_replay_scale.wal";
        write_wal(path, n);
        auto file_bytes = std::filesystem::file_size(path);

        size_t events = 0;
        uint64_t elapsed = replay_wal(path, events);
        double elapsed_s = static_cast<double>(elapsed) / 1e9;
        double evps = static_cast<double>(events) / elapsed_s;

        std::cout << std::setw(16) << n
                  << std::setw(16) << (std::to_string(file_bytes / 1024) + " KB")
                  << std::fixed << std::setprecision(2)
                  << std::setw(20) << evps / 1e6
                  << std::setprecision(1)
                  << static_cast<double>(elapsed) / static_cast<double>(events)
                  << "\n";
        std::filesystem::remove(path);
    }
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Recovery Benchmark        ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  All metrics are measured values on this benchmark platform.\n";
    std::cout << "  No projected or estimated figures.\n";

    bench_cold_vs_warm();
    bench_snapshot_restore();
    bench_wal_replay_scaling();

    return 0;
}
