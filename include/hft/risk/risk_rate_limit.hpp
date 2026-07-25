#pragma once

#include <cstdint>
#include <algorithm>

namespace hft::core::risk {

// A highly optimized, lock-free Token Bucket algorithm
class RateLimiter {
public:
    RateLimiter() = default;

    void configure(uint32_t capacity, uint32_t fill_rate_per_second, uint64_t clock_frequency) {
        capacity_ = capacity;
        tokens_ = capacity;
        fill_rate_ = fill_rate_per_second;
        clock_freq_ = clock_frequency;
        last_tick_ = 0;
    }

    bool consume(uint64_t current_tick) {
        if (last_tick_ == 0) {
            last_tick_ = current_tick;
        }

        // Calculate delta time and replenish tokens
        uint64_t delta_ticks = current_tick - last_tick_;
        uint64_t generated_tokens = (delta_ticks * fill_rate_) / clock_freq_;

        if (generated_tokens > 0) {
            tokens_ = std::min(capacity_, tokens_ + static_cast<uint32_t>(generated_tokens));
            last_tick_ = current_tick;
        }

        // Consume
        if (tokens_ > 0) {
            tokens_--;
            return true;
        }

        return false; // Rate Limit Breached!
    }

private:
    uint32_t capacity_{0};
    uint32_t tokens_{0};
    uint32_t fill_rate_{0};
    uint64_t clock_freq_{1};
    uint64_t last_tick_{0};
};

} // namespace hft::core::risk
