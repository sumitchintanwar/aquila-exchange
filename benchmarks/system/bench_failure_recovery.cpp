// benchmarks/system/bench_failure_recovery.cpp
//
// Level 2 — Failure and Recovery Benchmark
//
// Simulates three failure modes and measures time to recover to a
// consistent state. All timings use LatencyStats for full tail reporting.
//
//   1. Crash Recovery     — Write WAL, simulate crash (truncate), replay to last valid entry.
//   2. Corruption Recovery — Inject bit-flip, verify CRC32 detection, measure
//                            time to detect + skip to next valid entry.
//   3. WAL Truncation     — Truncate WAL mid-record, measure replay time to
//                            detect and stop at truncation boundary.
//
// Recovery is considered complete when the replayer returns all valid events
// and the CRC chain is intact up to the last readable entry.

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/storage/wal_writer.hpp>
#include <hft/storage/wal_replayer.hpp>
#include <hft/storage/wal_format.hpp>

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <unistd.h>
#include <fstream>
#include <iomanip>
#include <iostream>

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Shared WAL payload
// ─────────────────────────────────────────────────────────────────────────────
struct alignas(64) FaultPayload {
    uint64_t order_id;
    uint32_t price;
    uint32_t quantity;
    char     pad[48];
};

// ─────────────────────────────────────────────────────────────────────────────
// Write N entries to a WAL file
// ─────────────────────────────────────────────────────────────────────────────
static void write_wal(const std::string& path, size_t n) {
    std::filesystem::remove(path);
    WalWriter writer(path, FlushPolicy::ASYNC);
    FaultPayload p{};
    for (size_t i = 0; i < n; ++i) {
        p.order_id = i; p.price = 500'000; p.quantity = 100;
        writer.append(i + 1, 0, WalMessageType::NEW_ORDER, &p, sizeof(p));
    }
    writer.flush();
}

// ─────────────────────────────────────────────────────────────────────────────
// Replay WAL, count valid events, return elapsed ns
// ─────────────────────────────────────────────────────────────────────────────
static uint64_t replay_and_count(const std::string& path, size_t& count_out) {
    count_out = 0;
    
    // Evict from OS Page Cache to measure true NVMe read latency
    int fd = open(path.c_str(), O_RDONLY);
    if (fd >= 0) {
        posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED);
        close(fd);
    }
    
    uint64_t t0 = now_ns();
    WalReplayer replayer(path);
    auto entries = replayer.replay();
    count_out = entries.size();
    return now_ns() - t0;
}

// ─────────────────────────────────────────────────────────────────────────────
// 1. Crash Recovery
//    Simulates: write 100K entries, "crash" (truncate file by 1 entry), replay.
// ─────────────────────────────────────────────────────────────────────────────
static void bench_crash_recovery() {
    constexpr size_t N = 100'000;
    const std::string path = "bench_fault_crash.wal";

    write_wal(path, N);
    auto orig_size = std::filesystem::file_size(path);

    // Truncate the last 100 bytes to simulate a mid-write crash
    size_t truncated_size = (orig_size > 100) ? orig_size - 100 : orig_size;
    {
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(static_cast<std::streamoff>(truncated_size));
        f.close();
    }
    // Resize file to simulate OS-level truncation
    std::filesystem::resize_file(path, truncated_size);

    constexpr size_t REPS = 20;
    LatencyStats stats(REPS);
    size_t events = 0;
    for (size_t r = 0; r < REPS; ++r) {
        stats.record(replay_and_count(path, events));
    }

    std::cout << "\n=== Crash Recovery (WAL truncated by 100 bytes) ===\n";
    std::cout << "  WAL entries written: " << N << "\n";
    std::cout << "  Valid entries replayed: " << events << "\n";
    stats.print_report("Crash Recovery Replay Latency");
    std::filesystem::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// 2. Corruption Detection
//    Injects a single byte flip at offset 1024 (well inside a WAL entry).
//    Measures time for the replayer CRC check to detect the corruption.
// ─────────────────────────────────────────────────────────────────────────────
static void bench_corruption_detection() {
    constexpr size_t N = 50'000;
    const std::string path = "bench_fault_corrupt.wal";

    write_wal(path, N);

    // Flip one byte at offset 1024 (after the file header, inside an entry)
    {
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(1024);
        char byte = 0;
        f.read(&byte, 1);
        f.seekp(1024);
        byte = ~byte;  // bit-flip
        f.write(&byte, 1);
    }

    constexpr size_t REPS = 20;
    LatencyStats stats(REPS);
    size_t events = 0;
    for (size_t r = 0; r < REPS; ++r) {
        stats.record(replay_and_count(path, events));
    }

    std::cout << "\n=== Corruption Detection (single byte-flip at offset 1024) ===\n";
    std::cout << "  WAL entries written: " << N << "\n";
    std::cout << "  Valid entries before corruption: " << events << "\n";
    std::cout << "  (Replayer stops at first CRC32 failure)\n";
    stats.print_report("Corruption Detection Replay Latency");
    std::filesystem::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────
// 3. WAL Truncation at mid-record
//    Truncates the WAL file at exactly 60% of its size, then replays.
// ─────────────────────────────────────────────────────────────────────────────
static void bench_truncation_recovery() {
    constexpr size_t N = 100'000;
    const std::string path = "bench_fault_trunc.wal";

    write_wal(path, N);
    auto orig_size = std::filesystem::file_size(path);
    std::filesystem::resize_file(path, orig_size * 6 / 10);

    constexpr size_t REPS = 20;
    LatencyStats stats(REPS);
    size_t events = 0;
    for (size_t r = 0; r < REPS; ++r) {
        stats.record(replay_and_count(path, events));
    }

    std::cout << "\n=== Truncation Recovery (WAL truncated to 60% of size) ===\n";
    std::cout << "  WAL entries written: " << N << "\n";
    std::cout << "  Valid entries replayed: " << events << "\n";
    stats.print_report("Truncation Recovery Replay Latency");
    std::filesystem::remove(path);
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Failure Recovery Bench    ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  All recovery times are MEASURED on this platform.\n";

    bench_crash_recovery();
    bench_corruption_detection();
    bench_truncation_recovery();

    return 0;
}
