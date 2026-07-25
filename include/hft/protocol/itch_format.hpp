#pragma once

#include <cstdint>
#include <cstddef>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#endif

// Endianness helpers
inline uint64_t itch_bswap_64(uint64_t x) {
#ifdef _WIN32
    return _byteswap_uint64(x);
#else
    return __builtin_bswap64(x);
#endif
}

inline uint32_t itch_bswap_32(uint32_t x) {
#ifdef _WIN32
    return _byteswap_ulong(x);
#else
    return __builtin_bswap32(x);
#endif
}

inline uint16_t itch_bswap_16(uint16_t x) {
#ifdef _WIN32
    return _byteswap_ushort(x);
#else
    return __builtin_bswap16(x);
#endif
}

namespace hft::core::itch {
inline namespace v5 {

#pragma pack(push, 1)

// Universal UDP Datagram Header for B-ITCH
struct UdpDatagramHeader {
    char session_string[10];
    uint8_t reserved[6];       // Padding to reach 16 bytes.
    uint64_t sequence_number;  // 8 bytes. Exactly at offset 16.
    uint16_t message_count;    // 2 bytes. Exactly at offset 24.
};

// Internal Message Header (Every message inside the datagram has this)
struct MessageHeader {
    uint16_t length; // Length of the following message payload
    char type;
};

// Type 'A' (Add Order - 36 bytes payload + 2 bytes length = 38 bytes)
struct AddOrder {
    MessageHeader header;      // 3 bytes
    uint16_t stock_locate;     // 2 bytes
    uint16_t tracking_number;  // 2 bytes
    uint8_t timestamp[6];      // 6 bytes
    uint64_t order_ref_num;    // 8 bytes
    char side;                 // 1 byte ('B' or 'S')
    uint32_t shares;           // 4 bytes
    char stock[8];             // 8 bytes
    uint32_t price;            // 4 bytes
};

// Type 'E' (Order Executed - 31 bytes payload + 2 bytes length = 33 bytes)
struct ExecuteOrder {
    MessageHeader header;      // 3 bytes
    uint16_t stock_locate;     // 2 bytes
    uint16_t tracking_number;  // 2 bytes
    uint8_t timestamp[6];      // 6 bytes
    uint64_t order_ref_num;    // 8 bytes
    uint32_t executed_shares;  // 4 bytes
    uint64_t match_number;     // 8 bytes
};

#pragma pack(pop)

// Accessors (Network to Host)
inline uint64_t get_sequence_number(const UdpDatagramHeader* h) { return itch_bswap_64(h->sequence_number); }
inline uint64_t get_order_ref_num(const AddOrder* msg) { return itch_bswap_64(msg->order_ref_num); }

// Mutators (Host to Network)
inline void set_sequence_number(UdpDatagramHeader* h, uint64_t seq) { h->sequence_number = itch_bswap_64(seq); }
inline void set_order_ref_num(AddOrder* msg, uint64_t ref) { msg->order_ref_num = itch_bswap_64(ref); }

} // namespace v5
} // namespace hft::core::itch
