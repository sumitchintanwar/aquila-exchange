#pragma once

#include <hft/utils/snapshot_format.hpp>
#include <hft/utils/crc32.hpp>
#include <fstream>
#include <string>
#include <vector>
#include <stdexcept>
#include <iostream>

namespace hft::core {

#pragma pack(push, 1)
struct LogicalOrder {
    uint64_t order_id;
    uint32_t client_id;
    uint32_t price_index;
    uint32_t quantity;
    uint8_t side;
};
#pragma pack(pop)

struct SnapshotData {
    SnapshotHeader header;
    std::vector<LogicalOrder> orders;
};

/**
 * @brief Handles zero-overhead DMA binary dumps of engine memory for Point-in-Time Recovery
 */
class SnapshotEngine {
public:
    /**
     * @brief Dumps array of Logical Orders to disk (Bypasses ASLR).
     */
    static void save(const std::string& filepath, uint64_t gsn, uint64_t timestamp, 
                     const std::vector<LogicalOrder>& orders) {
        std::ofstream file(filepath, std::ios::out | std::ios::binary);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open snapshot file for writing: " + filepath);
        }

        SnapshotHeader header;
        header.magic = SNAPSHOT_MAGIC;
        header.version = 1;
        header.gsn = gsn;
        header.timestamp = timestamp;
        header.order_count = orders.size();

        // 1. Calculate running hardware CRC32
        uint32_t current_crc = HardwareCRC32::compute(&header, sizeof(header));
        if (!orders.empty()) {
            current_crc = HardwareCRC32::compute(orders.data(), orders.size() * sizeof(LogicalOrder), current_crc);
        }

        // 2. Stream Data to Disk
        file.write(reinterpret_cast<const char*>(&header), sizeof(header));
        if (!orders.empty()) {
            file.write(reinterpret_cast<const char*>(orders.data()), orders.size() * sizeof(LogicalOrder));
        }

        // 3. Seal the file with the Checksum Footer
        SnapshotFooter footer;
        footer.crc32 = current_crc;
        file.write(reinterpret_cast<const char*>(&footer), sizeof(footer));
        
        file.flush();
    }

    /**
     * @brief Hydrates the engine memory from disk, strictly verifying the hardware hash.
     */
    static SnapshotData load(const std::string& filepath) {
        std::ifstream file(filepath, std::ios::in | std::ios::binary);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open snapshot file for reading: " + filepath);
        }

        SnapshotData data;
        
        // 1. Validate Header
        file.read(reinterpret_cast<char*>(&data.header), sizeof(data.header));
        if (data.header.magic != SNAPSHOT_MAGIC) {
            throw std::runtime_error("[SNAPSHOT] FATAL: Invalid Magic Number.");
        }

        // 2. Allocate and Hydrate Buffers
        if (data.header.order_count > 0) {
            data.orders.resize(data.header.order_count);
            file.read(reinterpret_cast<char*>(data.orders.data()), data.header.order_count * sizeof(LogicalOrder));
        }

        // 3. Read Footer
        SnapshotFooter footer;
        file.read(reinterpret_cast<char*>(&footer), sizeof(footer));

        // 4. Validate Integrity
        uint32_t current_crc = HardwareCRC32::compute(&data.header, sizeof(data.header));
        if (data.header.order_count > 0) {
            current_crc = HardwareCRC32::compute(data.orders.data(), data.header.order_count * sizeof(LogicalOrder), current_crc);
        }

        if (current_crc != footer.crc32) {
            throw std::runtime_error("[SNAPSHOT] FATAL: Checksum mismatch. Snapshot Corrupted!");
        }

        std::cout << "[SNAPSHOT] Verified and Hydrated GSN: " << data.header.gsn << "\n";
        return data;
    }

    /**
     * @brief Validates the file checksum without fully allocating OrderBook memory.
     */
    static bool verify(const std::string& filepath) {
        try {
            std::ifstream file(filepath, std::ios::in | std::ios::binary);
            if (!file.is_open()) return false;

            SnapshotHeader header;
            file.read(reinterpret_cast<char*>(&header), sizeof(header));
            if (header.magic != SNAPSHOT_MAGIC) return false;

            uint32_t current_crc = HardwareCRC32::compute(&header, sizeof(header));
            
            // Stream chunks to compute hash without eating RAM
            std::vector<uint8_t> chunk(1024 * 1024); // 1MB chunks
            uint64_t total_payload = header.order_count * sizeof(LogicalOrder);
            uint64_t bytes_read = 0;

            while (bytes_read < total_payload) {
                uint64_t to_read = std::min<uint64_t>(chunk.size(), total_payload - bytes_read);
                file.read(reinterpret_cast<char*>(chunk.data()), to_read);
                current_crc = HardwareCRC32::compute(chunk.data(), to_read, current_crc);
                bytes_read += to_read;
            }

            SnapshotFooter footer;
            file.read(reinterpret_cast<char*>(&footer), sizeof(footer));
            
            return (current_crc == footer.crc32);
        } catch (...) {
            return false;
        }
    }
};

} // namespace hft::core
