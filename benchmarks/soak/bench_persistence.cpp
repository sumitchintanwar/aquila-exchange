#include <benchmark/benchmark.h>
#include <hft/storage/wal_writer.hpp>
#include <hft/storage/wal_replayer.hpp>
#include <hft/utils/snapshot_engine.hpp>
#include <hft/utils/crc32.hpp>
#include <filesystem>
#include <vector>

using namespace std;

using namespace hft::core;

struct MockTrade {
    uint64_t symbol_id;
    uint32_t quantity;
    uint32_t price;
};

// ---------------------------------------------------------
// 1. CPU-Only WAL Append (Hardware CRC32 + Serialization)
// ---------------------------------------------------------
static void BM_WalAppend_CPU_Only(benchmark::State& state) {
    MockTrade trade{1, 100, 50000};
    uint64_t gsn = 1;
    
    // We isolate the serialization and CRC32 cost by bypassing file I/O
    for (auto _ : state) {
        WalEntryHeader header;
        header.gsn = gsn++;
        header.timestamp = 1000000 + gsn;
        header.type = WalMessageType::NEW_ORDER;
        header.payload_size = sizeof(trade);

        uint32_t current_crc = HardwareCRC32::compute(&header, sizeof(header));
        current_crc = HardwareCRC32::compute(&trade, sizeof(trade), current_crc);
        
        benchmark::DoNotOptimize(current_crc);
    }
}
BENCHMARK(BM_WalAppend_CPU_Only)->Unit(benchmark::kNanosecond);


// ---------------------------------------------------------
// 2. fsync() Batch Size Parametric Sweep
// ---------------------------------------------------------
static void BM_WalFlush_Parametric(benchmark::State& state) {
    filesystem::remove("bench_parametric.wal");
    WalWriter writer("bench_parametric.wal", FlushPolicy::SYNC); // Force blocking flush
    MockTrade trade{1, 100, 50000};
    uint64_t gsn = 1;
    
    int batch_size = state.range(0);

    for (auto _ : state) {
        for (int i = 0; i < batch_size; ++i) {
            writer.append(gsn++, 1000000 + gsn, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
        }
        writer.flush(); // Force NVMe write
    }
    state.SetItemsProcessed(state.iterations() * batch_size);
    filesystem::remove("bench_parametric.wal");
}
// Sweep N = 1 (Blocking), N = 10, N = 100, N = 1000
BENCHMARK(BM_WalFlush_Parametric)->RangeMultiplier(10)->Range(1, 1000)->Unit(benchmark::kMicrosecond);


// ---------------------------------------------------------
// 3. DMA Snapshot Bandwidth
// ---------------------------------------------------------
static void BM_Snapshot_DMA_Bandwidth(benchmark::State& state) {
    filesystem::remove("bench_snap.snap");
    
    size_t bytes = state.range(0);
    vector<uint8_t> mock_arena(bytes / 2, 0x11);
    vector<uint8_t> mock_slab(bytes / 2, 0x22);

    for (auto _ : state) {
        SnapshotEngine::save("bench_snap.snap", 1000, 1000, 
                             mock_arena.data(), mock_arena.size(),
                             mock_slab.data(), mock_slab.size());
    }
    state.SetBytesProcessed(state.iterations() * bytes);
    filesystem::remove("bench_snap.snap");
}
// 10MB, 100MB, 1GB
BENCHMARK(BM_Snapshot_DMA_Bandwidth)->Arg(10 * 1024 * 1024)->Arg(100 * 1024 * 1024)->Arg(1024 * 1024 * 1024)->Unit(benchmark::kMillisecond);


// ---------------------------------------------------------
// 4. Replay Ingestion Throughput
// ---------------------------------------------------------
static void BM_WalReplay_Throughput(benchmark::State& state) {
    filesystem::remove("bench_replay.wal");
    
    // Generate 100,000 trades
    {
        WalWriter writer("bench_replay.wal", FlushPolicy::ASYNC);
        MockTrade trade{1, 100, 50000};
        for (uint64_t i = 1; i <= 100000; ++i) {
            writer.append(i, 1000000 + i, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
        }
        writer.flush();
    }

    for (auto _ : state) {
        WalReplayer replayer("bench_replay.wal");
        auto entries = replayer.replay();
        benchmark::DoNotOptimize(entries.size());
    }
    
    // Calculate MB/s
    auto file_size = filesystem::file_size("bench_replay.wal");
    state.SetBytesProcessed(state.iterations() * file_size);
    filesystem::remove("bench_replay.wal");
}
BENCHMARK(BM_WalReplay_Throughput)->Unit(benchmark::kMillisecond);

BENCHMARK_MAIN();
