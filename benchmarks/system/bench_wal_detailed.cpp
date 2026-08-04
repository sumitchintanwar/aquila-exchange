// benchmarks/system/bench_wal_detailed.cpp
//
// Level 2 — WAL Detailed Benchmark
//
// Measures WAL persistence performance with full tail statistics:
//
//   1. Append latency (per-call, async policy)       — p50–p99.99
//   2. Batch latency (10, 100, 1K messages per flush) — p50–p99.99
//   3. fsync latency                                  — p50–p99.99
//   4. Replay throughput                              — events/sec, GB/sec
//
// "Hardware Counter Projections" section intentionally omitted.
// All metrics are measured values from this benchmark platform.

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/storage/wal_writer.hpp>
#include <hft/storage/wal_replayer.hpp>
#include <hft/storage/wal_format.hpp>

#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Dummy 64-byte payload
// ─────────────────────────────────────────────────────────────────────────────
struct alignas(64) WalPayload {
    uint64_t order_id;
    uint32_t price;
    uint32_t quantity;
    char     symbol[8];
    char     pad[40];
};

static WalPayload make_payload(uint64_t id) {
    WalPayload p{};
    p.order_id = id;
    p.price    = 500'000;
    p.quantity = 100;
    std::memcpy(p.symbol, "AAPL    ", 8);
    return p;
}

// ─────────────────────────────────────────────────────────────────────────────
// 1. Per-call append latency (async — no fsync per call)
// ─────────────────────────────────────────────────────────────────────────────

static void bench_append_latency() {
    constexpr size_t N = 1'000'000;
    const std::string path = "bench_wal_append.wal";
    std::filesystem::remove(path);

    WalWriter writer(path, FlushPolicy::ASYNC);
    WalPayload p = make_payload(0);
    LatencyStats stats(N);

    for (size_t i = 0; i < N; ++i) {
        p.order_id = i;
        uint64_t t0 = now_ns();
        writer.append(i + 1, 0, WalMessageType::NEW_ORDER, &p, sizeof(p));
        stats.record(now_ns() - t0);
    }

    stats.print_report("WAL Append Latency (ASYNC, per-call)");
    std::filesystem::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// 2. Batch latency (measure time to write+flush a batch of N messages)
// ─────────────────────────────────────────────────────────────────────────────

static void bench_batch_latency() {
    std::cout << "\n=== WAL Batch Latency ===\n";
    std::cout << std::left
              << std::setw(12) << "Batch size"
              << std::setw(16) << "p50 (ns)"
              << std::setw(16) << "p99 (ns)"
              << std::setw(16) << "p99.9 (ns)"
              << "mean (ns)\n";
    std::cout << std::string(60, '-') << "\n";

    WalPayload p = make_payload(0);

    for (size_t batch : {10UL, 100UL, 1'000UL}) {
        const size_t reps   = 100'000 / batch;  // total messages = reps * batch
        const std::string path = "bench_wal_batch.wal";
        std::filesystem::remove(path);

        WalWriter writer(path, FlushPolicy::ASYNC);
        LatencyStats stats(reps);

        for (size_t r = 0; r < reps; ++r) {
            uint64_t t0 = now_ns();
            for (size_t j = 0; j < batch; ++j) {
                p.order_id = r * batch + j;
                writer.append(p.order_id + 1, 0, WalMessageType::NEW_ORDER, &p, sizeof(p));
            }
            writer.flush_block();   // flush userspace gather buffer only
            stats.record(now_ns() - t0);
        }

        auto rpt = stats.compute();
        std::cout << std::setw(12) << batch
                  << std::fixed << std::setprecision(1)
                  << std::setw(16) << rpt.p50_ns
                  << std::setw(16) << rpt.p99_ns
                  << std::setw(16) << rpt.p999_ns
                  << rpt.mean_ns << "\n";

        std::filesystem::remove(path);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 3. fsync latency
// ─────────────────────────────────────────────────────────────────────────────

static void bench_fsync_latency() {
    constexpr size_t N = 1'000;
    const std::string path = "bench_wal_fsync.wal";
    std::filesystem::remove(path);

    WalWriter writer(path, FlushPolicy::ASYNC);
    WalPayload p = make_payload(0);

    // Write a batch before each fsync
    LatencyStats stats(N);
    for (size_t i = 0; i < N; ++i) {
        // Write 100 messages
        for (size_t j = 0; j < 100; ++j) {
            p.order_id = i * 100 + j;
            writer.append(p.order_id + 1, 0, WalMessageType::NEW_ORDER, &p, sizeof(p));
        }
        // Time the fsync itself
        uint64_t t0 = now_ns();
        writer.flush();
        stats.record(now_ns() - t0);
    }

    stats.print_report("WAL fsync Latency (100 msgs written before each sync)");
    std::filesystem::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// 4. Replay throughput
// ─────────────────────────────────────────────────────────────────────────────

static void bench_replay_throughput() {
    constexpr size_t N_WRITE = 1'000'000;
    const std::string path = "bench_wal_replay.wal";
    std::filesystem::remove(path);

    // Write N_WRITE entries
    {
        WalWriter writer(path, FlushPolicy::ASYNC);
        WalPayload p = make_payload(0);
        for (size_t i = 0; i < N_WRITE; ++i) {
            p.order_id = i;
            writer.append(i + 1, 0, WalMessageType::NEW_ORDER, &p, sizeof(p));
        }
    }

    auto file_size = std::filesystem::file_size(path);

    // Replay and time it
    size_t events_replayed = 0;
    uint64_t t0 = now_ns();

    WalReplayer replayer(path);
    auto entries = replayer.replay();
    events_replayed = entries.size();

    uint64_t elapsed = now_ns() - t0;
    double   elapsed_s  = static_cast<double>(elapsed) / 1e9;
    double   events_per_sec = static_cast<double>(events_replayed) / elapsed_s;
    double   gb_per_sec = static_cast<double>(file_size) / elapsed_s / 1e9;

    std::cout << "\n=== WAL Replay Throughput (OS Page-Cached / In-Memory RAM Bandwidth) ===\n";
    std::cout << "  File size:      " << file_size / 1024 / 1024 << " MB\n";
    std::cout << "  Events replayed:" << events_replayed << "\n";
    std::cout << "  Elapsed:        " << std::fixed << std::setprecision(3)
              << elapsed_s << " s\n";
    std::cout << "  Throughput:     " << std::setprecision(2)
              << events_per_sec / 1e6 << " M events/sec\n";
    std::cout << "  Bandwidth:      " << gb_per_sec << " GB/sec\n";

    std::filesystem::remove(path);
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 WAL Detailed Benchmark    ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";

    bench_append_latency();
    bench_batch_latency();
    bench_fsync_latency();
    bench_replay_throughput();

    return 0;
}
