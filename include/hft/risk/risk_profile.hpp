#pragma once

#include <cstdint>

namespace hft::core::risk {

constexpr int MAX_SYMBOLS = 10000;

// RiskProfile fields (will be aligned tightly inside ClientHotContext)
struct RiskProfile {
    uint32_t max_shares_per_order;
    uint32_t max_notional_per_order;
    
    int64_t max_net_long_position;
    int64_t max_net_short_position;
    int64_t current_position; // Positive = Long, Negative = Short
};

struct RiskProfileCold {
    uint64_t stp_group_id; // Self-Trade Prevention Group
    // O(1) Symbol Authorization
    bool authorized_symbols[MAX_SYMBOLS];
};

} // namespace hft::core::risk
