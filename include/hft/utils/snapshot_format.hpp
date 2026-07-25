#pragma once

#include <cstdint>

namespace hft::core {

#pragma pack(push, 1) // Enforce strict 1-byte alignment for binary consistency

/**
 * @brief Identifies the layout of a Snapshot file
 */
struct SnapshotHeader {
    uint32_t magic;             // Must be "SNAP" (0x50414E53 in little-endian)
    uint16_t version;           // Engine serialization version
    uint64_t gsn;               // Global Sequence Number (Point in Time)
    uint64_t timestamp;         // Nanosecond Creation Timestamp
    uint64_t order_count;       // Number of LogicalOrders serialized
};

/**
 * @brief Hardware-accelerated CRC32-C Checksum of the entire file (Header + Payloads)
 */
struct SnapshotFooter {
    uint32_t crc32;
};

#pragma pack(pop)

constexpr uint32_t SNAPSHOT_MAGIC = 0x50414E53; // "SNAP"

} // namespace hft::core
