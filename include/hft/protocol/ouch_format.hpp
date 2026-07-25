#pragma once

#include <cstdint>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <arpa/inet.h>
#endif

// Endianness helpers
inline uint64_t bswap_64(uint64_t x) {
#ifdef _WIN32
    return _byteswap_uint64(x);
#else
    return __builtin_bswap64(x);
#endif
}

inline uint32_t bswap_32(uint32_t x) {
#ifdef _WIN32
    return _byteswap_ulong(x);
#else
    return __builtin_bswap32(x);
#endif
}

namespace hft::core::ouch {
inline namespace v42 {

#pragma pack(push, 1)

// Type 'O' (49 bytes)
struct EnterOrder {
    char type;                // 1 byte ('O')
    char token[14];           // 14 bytes
    char side;                // 1 byte ('B', 'S', 'S', 'T')
    uint32_t shares;          // 4 bytes (Big-Endian)
    char symbol[8];           // 8 bytes
    uint32_t price;           // 4 bytes (Big-Endian)
    uint32_t tif;             // 4 bytes (Big-Endian)
    char firm[4];             // 4 bytes
    char display;             // 1 byte
    char capacity;            // 1 byte
    char iso_eligibility;     // 1 byte
    uint32_t min_qty;         // 4 bytes (Big-Endian)
    char cross_type;          // 1 byte
    char customer_type;       // 1 byte
};

// Type 'X' (19 bytes)
struct CancelOrder {
    char type;                // 1 byte ('X')
    char token[14];           // 14 bytes
    uint32_t shares;          // 4 bytes (Big-Endian)
};

// Type 'A' (58 bytes)
struct OrderAccepted {
    char type;                // 1 byte ('A')
    char token[14];           // 14 bytes
    char side;                // 1 byte
    uint32_t shares;          // 4 bytes (Big-Endian)
    char symbol[8];           // 8 bytes
    uint32_t price;           // 4 bytes (Big-Endian)
    uint32_t tif;             // 4 bytes (Big-Endian)
    char firm[4];             // 4 bytes
    char display;             // 1 byte
    uint64_t order_ref_num;   // 8 bytes (Big-Endian)
    char capacity;            // 1 byte
    char iso_eligibility;     // 1 byte
    uint32_t min_qty;         // 4 bytes (Big-Endian)
    char cross_type;          // 1 byte
    char order_state;         // 1 byte
    char bbo_weight_indicator;// 1 byte
};

// Type 'E' (32 bytes)
struct OrderExecuted {
    char type;                // 1 byte ('E')
    char token[14];           // 14 bytes
    uint32_t executed_shares; // 4 bytes (Big-Endian)
    uint32_t execution_price; // 4 bytes (Big-Endian)
    char liquidity_flag;      // 1 byte
    uint64_t match_number;    // 8 bytes (Big-Endian)
};

// Type 'S' (10 bytes)
struct SystemEvent {
    char type;                // 1 byte ('S')
    uint64_t timestamp;       // 8 bytes (Big-Endian)
    char event_code;          // 1 byte (e.g. 'S'=Start, 'E'=End, 'H'=Halt)
};

#pragma pack(pop)

// Helper methods for safe access (Network to Host)
inline uint32_t get_shares(const EnterOrder* msg) { return bswap_32(msg->shares); }
inline uint32_t get_price(const EnterOrder* msg) { return bswap_32(msg->price); }
inline uint32_t get_shares(const CancelOrder* msg) { return bswap_32(msg->shares); }
inline uint32_t get_shares(const OrderAccepted* msg) { return bswap_32(msg->shares); }
inline uint32_t get_price(const OrderAccepted* msg) { return bswap_32(msg->price); }
inline uint64_t get_order_ref_num(const OrderAccepted* msg) { return bswap_64(msg->order_ref_num); }
inline uint32_t get_executed_shares(const OrderExecuted* msg) { return bswap_32(msg->executed_shares); }
inline uint32_t get_execution_price(const OrderExecuted* msg) { return bswap_32(msg->execution_price); }
inline uint64_t get_match_number(const OrderExecuted* msg) { return bswap_64(msg->match_number); }
inline uint64_t get_timestamp(const SystemEvent* msg) { return bswap_64(msg->timestamp); }

// Helper methods for assignment (Host to Network)
inline void set_shares(EnterOrder* msg, uint32_t s) { msg->shares = bswap_32(s); }
inline void set_price(EnterOrder* msg, uint32_t p) { msg->price = bswap_32(p); }
inline void set_shares(CancelOrder* msg, uint32_t s) { msg->shares = bswap_32(s); }
inline void set_shares(OrderAccepted* msg, uint32_t s) { msg->shares = bswap_32(s); }
inline void set_price(OrderAccepted* msg, uint32_t p) { msg->price = bswap_32(p); }
inline void set_order_ref_num(OrderAccepted* msg, uint64_t o) { msg->order_ref_num = bswap_64(o); }
inline void set_executed_shares(OrderExecuted* msg, uint32_t s) { msg->executed_shares = bswap_32(s); }
inline void set_execution_price(OrderExecuted* msg, uint32_t p) { msg->execution_price = bswap_32(p); }
inline void set_match_number(OrderExecuted* msg, uint64_t m) { msg->match_number = bswap_64(m); }
inline void set_timestamp(SystemEvent* msg, uint64_t t) { msg->timestamp = bswap_64(t); }

} // namespace v42
} // namespace hft::core::ouch
