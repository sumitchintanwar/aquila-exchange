#include <iostream>
#include <chrono>
#include <vector>
#include <filesystem>
#include "snapshot_engine.hpp"
#include "order_book.hpp"
#include "allocator.hpp"

using namespace std;

using namespace hft::core;

int main() {
    string snap_path = "mini_hydrate.snap";
    
    // Create a 100MB snapshot footprint (approx 500,000 orders)
    cout << "[BENCH] Generating 500,000 Logical Orders...\n";
    vector<LogicalOrder> logical_orders;
    for (uint32_t i = 0; i < 500000; i++) {
        logical_orders.push_back({i, 1, 5000 + (i % 100), 100, 0});
    }
    SnapshotEngine::save(snap_path, 1000, 1000, logical_orders);
    
    OrderBookSide<10000, Side::BUY> bid_book;
    SlabAllocator<Order, 500000> allocator;
    
    cout << "[BENCH] Timing Snapshot Hydration Pipeline...\n";
    auto start = chrono::high_resolution_clock::now();
    
    // 1. Read from disk and verify hardware CRC32
    SnapshotData data = SnapshotEngine::load(snap_path);
    
    // 2. Rebuild structural integrity (O(N))
    bid_book.rebuild_from_logical_snapshot(data.orders, allocator);
    
    auto end = chrono::high_resolution_clock::now();
    auto diff = chrono::duration_cast<chrono::microseconds>(end - start).count();
    
    cout << "[BENCH] Snapshot Hydration Latency: " << diff << " microseconds\n";
    cout << "[BENCH] Throughput: " << (500000.0 / (diff / 1000000.0)) / 1000000.0 << " M_Ops/sec\n";
    
    filesystem::remove(snap_path);
    return 0;
}
