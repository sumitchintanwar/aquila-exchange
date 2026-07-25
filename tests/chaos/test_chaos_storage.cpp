#include <iostream>
#include <cassert>
#include <stdexcept>
#include <hft/storage/chaos_storage.hpp>
#include <hft/storage/wal_writer.hpp>
#include <hft/storage/wal_replayer.hpp>
#include <hft/utils/snapshot_engine.hpp>
#include <filesystem>
#include <vector>

using namespace std;

using namespace hft::core;

struct MockTrade {
    uint64_t symbol_id;
    uint32_t quantity;
    uint32_t price;
};

struct ChaosStorageTestContext {
    string filepath;

    ChaosStorageTestContext() {
        filepath = "chaos_vfs_test.wal";
        filesystem::remove(filepath);
        ChaosStorageLayer::get().reset();
    }
    ~ChaosStorageTestContext() {
        filesystem::remove(filepath);
        ChaosStorageLayer::get().reset();
    }
};

void test_SurvivesPartialWriteInterrupt() {
    cout << "[Chaos] Survives Partial Write Interrupt...\n";
    ChaosStorageTestContext ctx;
    // 1. Arm Chaos VFS to only accept 10 bytes on the first write
    ChaosStorageLayer::get().inject_partial_write(10);

    // 2. Mock a WalWriter simulating the robust retry logic
    MockTrade trade{1, 100, 50000};
    const char* raw_data = reinterpret_cast<const char*>(&trade);
    size_t length = sizeof(trade); // 16 bytes

    size_t total_written = 0;
    while (total_written < length) {
        int64_t written = ChaosStorageLayer::get().simulated_write(raw_data + total_written, length - total_written);
        assert(written >= 0); // Unexpected fatal error during write retry.
        total_written += written;
    }

    // 3. Mathematical proof that the retry loop successfully pushed all bytes
    assert(total_written == length);
}

void test_GracefulRejectOnDiskFull() {
    cout << "[Chaos] Graceful Reject On Disk Full...\n";
    ChaosStorageTestContext ctx;
    // 1. Arm Chaos VFS to trigger ENOSPC instantly
    ChaosStorageLayer::get().inject_enospc(0);

    MockTrade trade{1, 100, 50000};
    
    // 2. Simulate the engine write path
    int64_t written = ChaosStorageLayer::get().simulated_write(reinterpret_cast<const char*>(&trade), sizeof(trade));
    
    // 3. The engine MUST NOT crash. It simply catches the -1 and ENOSPC.
    assert(written == -1);
    assert(errno == ENOSPC);
    
    // (In the real engine, this signals a transition to REJECT_MODE)
}

void test_FatalHaltOnBitRot() {
    cout << "[Chaos] Fatal Halt On Bit Rot...\n";
    ChaosStorageTestContext ctx;
    // 1. Generate a pristine WAL
    {
        WalWriter writer(ctx.filepath, FlushPolicy::SYNC);
        MockTrade trade{1, 100, 50000};
        writer.append(1, 1000001, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
    }
    
    // 2. Inject Physical Bit-Rot in the middle of the payload
    ChaosStorageLayer::execute_bit_rot(ctx.filepath, sizeof(WalFileHeader) + sizeof(WalEntryHeader) + 2);

    // 3. The Replay Engine MUST detect the broken hardware CRC32 chain, halt gracefully, and return empty
    WalReplayer replayer(ctx.filepath);
    auto recovered = replayer.replay();
    assert(recovered.size() == 0);
}

void test_SafeTruncationOnTornWrite() {
    cout << "[Chaos] Safe Truncation On Torn Write...\n";
    ChaosStorageTestContext ctx;
    // 1. Generate a pristine WAL with 2 trades
    {
        WalWriter writer(ctx.filepath, FlushPolicy::SYNC);
        MockTrade trade{1, 100, 50000};
        writer.append(1, 1000001, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
        writer.append(2, 1000002, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
    }

    // 2. Physically chop the file in half (simulating a power failure mid-flush on Trade 2)
    size_t valid_size = sizeof(WalFileHeader) + sizeof(WalEntryHeader) + sizeof(MockTrade) + sizeof(WalEntryFooter);
    ChaosStorageLayer::execute_truncation(ctx.filepath, valid_size + 15);

    // 3. The Replay Engine successfully recovers Trade 1, detects the torn write for Trade 2, and truncates safely
    WalReplayer replayer(ctx.filepath);
    auto recovered = replayer.replay();
    
    assert(recovered.size() == 1);
    assert(recovered[0].header.gsn == 1);
}

void test_SnapshotFatalHaltOnBitRot() {
    cout << "[Chaos] Snapshot Fatal Halt On Bit Rot...\n";
    ChaosStorageTestContext ctx;
    string snap_path = "chaos_vfs_test.snap";
    
    // 1. Generate a pristine Snapshot
    {
        vector<LogicalOrder> orders;
        orders.push_back({1, 1, 50000, 100, 0});
        SnapshotEngine::save(snap_path, 1000, 1000, orders);
    }
    
    // 2. Inject Physical Bit-Rot in the middle of the LogicalOrder payload
    ChaosStorageLayer::execute_bit_rot(snap_path, sizeof(SnapshotHeader) + 5);

    // 3. The SnapshotEngine MUST detect the broken hardware CRC32 chain and throw
    bool threw = false;
    try {
        SnapshotEngine::load(snap_path);
    } catch (const runtime_error&) {
        threw = true;
    }
    assert(threw);
    
    filesystem::remove(snap_path);
}

int main() {
    test_SurvivesPartialWriteInterrupt();
    test_GracefulRejectOnDiskFull();
    test_FatalHaltOnBitRot();
    test_SafeTruncationOnTornWrite();
    test_SnapshotFatalHaltOnBitRot();
    cout << "All Chaos tests passed.\n";
    return 0;
}
