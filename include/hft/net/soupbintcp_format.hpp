#pragma once

#include <cstdint>

#ifdef _WIN32
#include <winsock2.h>
#pragma comment(lib, "ws2_32.lib")
#else
#include <arpa/inet.h>
#endif

namespace hft::core::soupbintcp {
inline namespace v3 {

#pragma pack(push, 1)

// All SoupBinTCP packets begin with a 2-byte length and 1-byte packet type
struct PacketHeader {
    uint16_t length; // Big-endian
    char type;
};

// Type 'L'
struct LoginRequestPacket {
    PacketHeader header;
    char username[6];
    char password[10];
    char requested_session[10]; // e.g. "       " or specific session
    char requested_sequence_number[20]; // Right-justified ASCII spaces
};

// Type 'A'
struct LoginAcceptedPacket {
    PacketHeader header;
    char session[10];
    char sequence_number[20];
};

// Type 'J'
struct LoginRejectedPacket {
    PacketHeader header;
    char reject_reason_code;
};

// Type 'S'
struct SequencedDataPacket {
    PacketHeader header;
    // Followed by raw binary payload
};

// Type 'U'
struct UnsequencedDataPacket {
    PacketHeader header;
    // Followed by raw binary payload
};

// Server Heartbeat Type 'H', Client Heartbeat Type 'R', Logout Request Type 'O'
// These are just headers (Length = 1, Type = 'H'/'R'/'O')
struct HeaderOnlyPacket {
    PacketHeader header;
};

#pragma pack(pop)

// Helper to safely get the length in host byte order
inline uint16_t get_packet_length(const PacketHeader* header) {
    return ntohs(header->length);
}

// Helper to set length in network byte order
inline void set_packet_length(PacketHeader* header, uint16_t length) {
    header->length = htons(length);
}

} // namespace v3
} // namespace hft::core::soupbintcp
