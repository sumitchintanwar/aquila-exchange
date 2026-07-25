#pragma once
#include <cstdint>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <hft/matcher/order_book.hpp> // For Side

namespace hft::core {

enum class WalEventType : uint8_t {
    INSERT = 0,
    CANCEL = 1,
    CHECKPOINT = 2
};

#pragma pack(push, 1)
struct WalRecord {
    uint64_t sequence;
    uint64_t timestamp;
    WalEventType type;
    uint64_t order_id;
    uint32_t price;
    uint32_t qty;
    Side side;
};

struct CheckpointRecord {
    uint64_t sequence;
    uint32_t state_hash;
};
#pragma pack(pop)

class WalWriter {
public:
    WalWriter(const std::string& filename) {
        file_.open(filename, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!file_.is_open()) throw std::runtime_error("Failed to open WAL file for writing.");
    }

    void write_order(uint64_t seq, uint64_t ts, WalEventType type, uint64_t id, uint32_t px, uint32_t qty, Side side) {
        WalRecord rec{seq, ts, type, id, px, qty, side};
        file_.write(reinterpret_cast<const char*>(&rec), sizeof(WalRecord));
    }

    void write_checkpoint(uint64_t seq, uint32_t hash) {
        // We write checkpoints to the same file, marked by CHECKPOINT type
        WalRecord rec{seq, 0, WalEventType::CHECKPOINT, 0, hash, 0, Side::BUY};
        file_.write(reinterpret_cast<const char*>(&rec), sizeof(WalRecord));
    }

private:
    std::ofstream file_;
};

class WalReader {
public:
    WalReader(const std::string& filename) {
        file_.open(filename, std::ios::binary | std::ios::in);
        if (!file_.is_open()) throw std::runtime_error("Failed to open WAL file for reading.");
    }

    bool read(WalRecord& rec) {
        return (bool)file_.read(reinterpret_cast<char*>(&rec), sizeof(WalRecord));
    }

private:
    std::ifstream file_;
};

} // namespace hft::core
