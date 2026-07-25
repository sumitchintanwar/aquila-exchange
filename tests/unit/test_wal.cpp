#include <iostream>
#include <cassert>
#include <hft/storage/wal_writer.hpp>
#include <hft/storage/wal_replayer.hpp>
#include <fstream>
#include <filesystem>

using namespace std;

using namespace hft::core;

struct DummyTrade {
    uint64_t symbol_id;
    uint32_t quantity;
    uint32_t price;
};

struct WalTestContext {
    string filepath;

    WalTestContext() {
        filepath = "test_engine.wal";
        filesystem::remove(filepath);
    }
    ~WalTestContext() {
        filesystem::remove(filepath);
    }
};

void test_WriteAndReplayPerfectSequence() {
    cout << "[WAL] Write And Replay Perfect Sequence...\n";
    WalTestContext ctx;
    {
        WalWriter writer(ctx.filepath, FlushPolicy::BATCH_100);
        
        DummyTrade trade1{100, 50, 15000};
        writer.append(1001, 1690000000100, WalMessageType::NEW_ORDER, &trade1, sizeof(trade1));
        
        DummyTrade trade2{200, 10, 50000};
        writer.append(1002, 1690000000150, WalMessageType::NEW_ORDER, &trade2, sizeof(trade2));
    }

    WalReplayer replayer(ctx.filepath);
    auto entries = replayer.replay();

    assert(entries.size() == 2);
    
    assert(entries[0].header.gsn == 1001);
    DummyTrade* rec_trade1 = reinterpret_cast<DummyTrade*>(entries[0].payload.data());
    assert(rec_trade1->symbol_id == 100);
    assert(rec_trade1->quantity == 50);

    assert(entries[1].header.gsn == 1002);
    DummyTrade* rec_trade2 = reinterpret_cast<DummyTrade*>(entries[1].payload.data());
    assert(rec_trade2->symbol_id == 200);
    assert(rec_trade2->price == 50000);
}

void test_DetectsHashChainCorruption() {
    cout << "[WAL] Detects Hash Chain Corruption...\n";
    WalTestContext ctx;
    {
        WalWriter writer(ctx.filepath, FlushPolicy::SYNC);
        for(int i = 0; i < 5; ++i) {
            DummyTrade trade{uint64_t(i), 10, 100};
            writer.append(1000 + i, 1690000000000 + i, WalMessageType::NEW_ORDER, &trade, sizeof(trade));
        }
    } // File closed

    // Physically corrupt the file by flipping a bit in the 3rd message payload
    {
        fstream file(ctx.filepath, ios::in | ios::out | ios::binary);
        file.seekp(sizeof(WalFileHeader) + (2 * (sizeof(WalEntryHeader) + sizeof(DummyTrade) + sizeof(WalEntryFooter))) + sizeof(WalEntryHeader) + 2);
        char corrupt_byte = 0xFF;
        file.write(&corrupt_byte, 1);
        file.flush();
    }

    WalReplayer replayer(ctx.filepath);
    auto entries = replayer.replay();

    // The replayer MUST halt at the 3rd message and only return the first 2.
    assert(entries.size() == 2);
    assert(entries[0].header.gsn == 1000);
    assert(entries[1].header.gsn == 1001);
}

int main() {
    test_WriteAndReplayPerfectSequence();
    test_DetectsHashChainCorruption();
    cout << "All WAL tests passed.\n";
    return 0;
}
