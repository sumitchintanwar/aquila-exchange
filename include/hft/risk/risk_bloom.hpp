#pragma once

#include <cstdint>
#include <array>
#include <cstring>

namespace hft::core::risk {

// A fast O(1) hash ring buffer to detect duplicate OrderTokens
class DuplicateDetector {
public:
    static constexpr size_t RING_SIZE = 1024;
    static constexpr size_t HASH_SIZE = 2048; // Power of 2

    DuplicateDetector() {
        head_idx_.fill(0xFFFF);
        ring_.fill(0);
        next_idx_.fill(0xFFFF);
    }

    bool is_duplicate(const char* token) {
        uint64_t hash = fnv1a_hash(token);
        if (hash == 0) hash = 1;

        size_t bucket = hash & (HASH_SIZE - 1);
        
        // O(1) hash lookup
        uint16_t curr = head_idx_[bucket];
        while (curr != 0xFFFF) {
            if (ring_[curr] == hash) return true; // Duplicate!
            curr = next_idx_[curr];
        }

        // Not a duplicate. Record it.
        uint16_t oldest = current_head_;
        
        // Evict oldest from its bucket
        if (ring_[oldest] != 0) {
            size_t old_bucket = ring_[oldest] & (HASH_SIZE - 1);
            uint16_t* ptr = &head_idx_[old_bucket];
            while (*ptr != 0xFFFF) {
                if (*ptr == oldest) {
                    *ptr = next_idx_[oldest];
                    break;
                }
                ptr = &next_idx_[*ptr];
            }
        }

        // Insert new
        ring_[oldest] = hash;
        next_idx_[oldest] = head_idx_[bucket];
        head_idx_[bucket] = oldest;

        current_head_ = (current_head_ + 1) % RING_SIZE;
        return false;
    }

private:
    // 64-bit FNV-1a Hash
    static uint64_t fnv1a_hash(const char* str) {
        uint64_t hash = 14695981039346656037ULL;
        for (int i = 0; i < 14; ++i) { // B-OUCH tokens are exactly 14 bytes
            hash ^= static_cast<uint8_t>(str[i]);
            hash *= 1099511628211ULL;
        }
        return hash;
    }

    std::array<uint16_t, HASH_SIZE> head_idx_;
    std::array<uint64_t, RING_SIZE> ring_;
    std::array<uint16_t, RING_SIZE> next_idx_;
    uint16_t current_head_{0};
};

} // namespace hft::core::risk
