#pragma once

#include <hft/protocol/ouch_format.hpp>
#include <vector>
#include <string>
#include <fstream>
#include <stdexcept>

namespace hft::core::replay {

struct ReplayPacket {
    uint64_t historical_timestamp_ns;
    std::vector<uint8_t> payload;
};

// Abstract interface for data sources
class DataSource {
public:
    virtual ~DataSource() = default;
    virtual bool has_next() = 0;
    virtual ReplayPacket next() = 0;
};

// Native Binary WAL Reader
class WalReader : public DataSource {
public:
    WalReader(const std::string& filename) : file_(filename, std::ios::binary) {
        if (!file_.is_open()) {
            throw std::runtime_error("Failed to open WAL file: " + filename);
        }
    }

    bool has_next() override {
        return file_.peek() != EOF;
    }

    ReplayPacket next() override {
        ReplayPacket packet;
        
        // Read 8-byte timestamp
        file_.read(reinterpret_cast<char*>(&packet.historical_timestamp_ns), 8);
        
        // Read 2-byte length
        uint16_t length;
        file_.read(reinterpret_cast<char*>(&length), 2);
        
        // Read payload
        packet.payload.resize(length);
        file_.read(reinterpret_cast<char*>(packet.payload.data()), length);
        
        return packet;
    }

private:
    std::ifstream file_;
};

// Mock PCAP Reader (simulates stripping Ethernet/IP/UDP headers)
class PcapReader : public DataSource {
public:
    PcapReader(const std::vector<ReplayPacket>& memory_mock) : mock_data_(memory_mock), idx_(0) {}

    bool has_next() override {
        return idx_ < mock_data_.size();
    }

    ReplayPacket next() override {
        // In a real implementation, this would strip the 42-byte OSI headers
        return mock_data_[idx_++];
    }

private:
    std::vector<ReplayPacket> mock_data_;
    size_t idx_;
};

} // namespace hft::core::replay
