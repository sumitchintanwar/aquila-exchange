#include <iostream>
#include <cassert>
#include <hft/utils/snapshot_engine.hpp>
#include <filesystem>
#include <cstring>
#include <stdexcept>

using namespace std;

using namespace hft::core;

struct SnapshotTestContext {
    string filepath;

    SnapshotTestContext() {
        filepath = "test_engine.snap";
        filesystem::remove(filepath);
    }
    ~SnapshotTestContext() {
        filesystem::remove(filepath);
    }
};

void test_SaveAndLoadMemoryIntegrity() {
    cout << "[Snapshot] Save And Load Memory Integrity...\n";
    SnapshotTestContext ctx;
    // 1. Mock Logical Orders
    vector<LogicalOrder> mock_orders;
    for (int i = 0; i < 100; ++i) {
        mock_orders.push_back({static_cast<uint64_t>(i), 1000, 50, 100, 1});
    }

    // 2. Save
    SnapshotEngine::save(ctx.filepath, 50000, 1690000000000, mock_orders);
    
    // 3. Verify standalone
    assert(SnapshotEngine::verify(ctx.filepath));

    // 4. Load & Assert
    SnapshotData data = SnapshotEngine::load(ctx.filepath);
    
    assert(data.header.gsn == 50000);
    assert(data.header.order_count == mock_orders.size());

    // Memcmp proves exact DMA binary hydration
    assert(memcmp(mock_orders.data(), data.orders.data(), mock_orders.size() * sizeof(LogicalOrder)) == 0);
}

void test_HaltsOnCorruption() {
    cout << "[Snapshot] Halts On Corruption...\n";
    SnapshotTestContext ctx;
    vector<LogicalOrder> mock_orders;
    for (int i = 0; i < 100; ++i) {
        mock_orders.push_back({static_cast<uint64_t>(i), 1000, 50, 100, 1});
    }

    SnapshotEngine::save(ctx.filepath, 50000, 1690000000000, mock_orders);

    // Physically flip a bit in the middle of the order dump
    {
        fstream file(ctx.filepath, ios::in | ios::out | ios::binary);
        file.seekp(sizeof(SnapshotHeader) + 10); // Into the payload
        char corrupt_byte = 0xFF;
        file.write(&corrupt_byte, 1);
        file.flush();
    }

    // Verify MUST fail
    assert(!SnapshotEngine::verify(ctx.filepath));

    // Load MUST throw
    bool threw = false;
    try {
        SnapshotEngine::load(ctx.filepath);
    } catch (const runtime_error&) {
        threw = true;
    }
    assert(threw);
}

int main() {
    test_SaveAndLoadMemoryIntegrity();
    test_HaltsOnCorruption();
    cout << "All Snapshot tests passed.\n";
    return 0;
}
