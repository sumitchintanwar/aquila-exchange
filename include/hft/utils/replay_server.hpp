#pragma once

#include <hft/protocol/itch_format.hpp>
#include <vector>
#include <map>
#include <iostream>

namespace hft::core::itch {

// Simulates the historical Write-Ahead Log for market data
struct WalEntry {
    uint64_t sequence;
    std::vector<uint8_t> payload;
};

class ReplayServer {
public:
    // In production, this reads from disk.
    void inject_history(uint64_t sequence, const uint8_t* datagram, size_t length) {
        history_[sequence] = std::vector<uint8_t>(datagram, datagram + length);
    }

    // Called by a client via TCP to request a missing packet
    std::vector<uint8_t> request_gap_fill(uint64_t missing_sequence) {
        auto it = history_.find(missing_sequence);
        if (it != history_.end()) {
            std::cout << "[TCP Replay Server] Hydrating missing Sequence: " << missing_sequence << "\n";
            return it->second;
        }
        std::cout << "[TCP Replay Server] FATAL: Sequence " << missing_sequence << " not found in WAL.\n";
        return {};
    }

private:
    std::map<uint64_t, std::vector<uint8_t>> history_;
};

} // namespace hft::core::itch
