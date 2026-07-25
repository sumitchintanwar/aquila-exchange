#include <benchmark/benchmark.h>
#include <hft/storage/wal_writer.hpp>
#include <filesystem>

using namespace std;

using namespace hft::core;

struct alignas(64) DummyTradeBench {
    uint64_t symbol_id;
    uint32_t quantity;
    uint32_t price;
    char pad[44]; // Fill to 64 bytes
};

static void BM_WalAppend_Async(benchmark::State& state) {
    filesystem::remove("bench_async.wal");
    WalWriter writer("bench_async.wal", FlushPolicy::ASYNC);
    DummyTradeBench trade{1, 100, 500};
    uint64_t gsn = 1;

    for (auto _ : state) {
        writer.append(gsn++, 1000000000, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
    }
    state.SetItemsProcessed(state.iterations());
    filesystem::remove("bench_async.wal");
}
BENCHMARK(BM_WalAppend_Async)->Unit(benchmark::kNanosecond);

static void BM_WalAppend_Sync(benchmark::State& state) {
    filesystem::remove("bench_sync.wal");
    WalWriter writer("bench_sync.wal", FlushPolicy::SYNC);
    DummyTradeBench trade{1, 100, 500};
    uint64_t gsn = 1;

    for (auto _ : state) {
        writer.append(gsn++, 1000000000, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
    }
    state.SetItemsProcessed(state.iterations());
    filesystem::remove("bench_sync.wal");
}
BENCHMARK(BM_WalAppend_Sync)->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
