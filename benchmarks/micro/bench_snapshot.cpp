#include <benchmark/benchmark.h>
#include <hft/utils/snapshot_engine.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <filesystem>
#include <vector>

using namespace std;

using namespace hft::core;

static void BM_SnapshotSave_100MB(benchmark::State& state) {
    filesystem::remove("bench_snap.snap");
    
    // Create an OrderBook and allocate orders
    OrderBookSide<10000, Side::BUY> bid_book;
    SlabAllocator<Order, 100000> allocator;
    
    // Simulate 100,000 active resting orders
    for (uint32_t i = 0; i < 100000; i++) {
        Order* order = allocator.allocate();
        order->order_id = i;
        order->client_id = 1;
        order->price_index = 5000 + (i % 100);
        order->quantity = 100;
        order->side = Side::BUY;
        bid_book.insert(order);
    }

    for (auto _ : state) {
        // 1. Extract to LogicalOrders (O(N))
        vector<LogicalOrder> logical_orders = bid_book.extract_logical_snapshot();
        
        // 2. Stream to disk and CRC32
        SnapshotEngine::save("bench_snap.snap", 1000, 1000, logical_orders);
    }
    
    state.SetBytesProcessed(state.iterations() * 100000 * sizeof(LogicalOrder));
    filesystem::remove("bench_snap.snap");
}
// This measures end-to-end Logical Extraction + File I/O + hardware CRC32
BENCHMARK(BM_SnapshotSave_100MB)->Unit(benchmark::kMillisecond);

static void BM_SnapshotHydrate_100MB(benchmark::State& state) {
    string snap_path = "bench_hydrate.snap";
    
    // Create a 100MB snapshot
    vector<LogicalOrder> logical_orders;
    for (uint32_t i = 0; i < 100000; i++) {
        logical_orders.push_back({i, 1, 5000 + (i % 100), 100, 0});
    }
    SnapshotEngine::save(snap_path, 1000, 1000, logical_orders);

    OrderBookSide<10000, Side::BUY> bid_book;
    SlabAllocator<Order, 100000> allocator;

    for (auto _ : state) {
        // 1. Read from disk and verify hardware CRC32
        SnapshotData data = SnapshotEngine::load(snap_path);
        
        // 2. Rebuild structural integrity (O(N))
        bid_book.rebuild_from_logical_snapshot(data.orders, allocator);
    }
    
    state.SetBytesProcessed(state.iterations() * 100000 * sizeof(LogicalOrder));
    filesystem::remove(snap_path);
}
// This measures end-to-end File I/O + hardware CRC32 + Re-allocation & Re-linking
BENCHMARK(BM_SnapshotHydrate_100MB)->Unit(benchmark::kMillisecond);

BENCHMARK_MAIN();
