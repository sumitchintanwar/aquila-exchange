#pragma once

#include <cstdint>
#include <cstddef>

namespace hft::core {

#pragma pack(push, 1) // Strictly pack structures to 1-byte alignment to prevent compiler padding in disk writes

/**
 * @brief Identifies the type of binary payload in the WAL
 */
enum class WalMessageType : uint16_t {
    NEW_ORDER = 1,
    CANCEL_ORDER = 2,
    MODIFY_ORDER = 3,
    SNAPSHOT_MARKER = 99
};

/**
 * @brief Global file header at the top of every WAL file
 */
struct WalFileHeader {
    uint32_t magic = 0x48465457; // "HFTW"
    uint16_t version = 1;
    uint32_t file_id;
    uint64_t creation_timestamp;
    uint32_t header_checksum; // CRC32 of the header itself
};

/**
 * @brief The Header appended before every binary payload
 */
struct WalEntryHeader {
    uint64_t gsn;             // Global Sequence Number
    uint64_t timestamp;       // Ingestion Nanosecond Timestamp
    uint32_t payload_length;  // Length of the subsequent binary payload
    WalMessageType type;      // Message Type Identifier
};

/**
 * @brief The Footer appended after every binary payload
 */
struct WalEntryFooter {
    uint32_t crc32;           // Chained CRC32 of (Header + Payload), seeded with the previous message's CRC32
};

#pragma pack(pop)

} // namespace hft::core
