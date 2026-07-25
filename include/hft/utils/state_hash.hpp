#pragma once

#include <hft/utils/crc32.hpp>
#include <cstdint>

namespace hft::core {

/**
 * @brief Maintains a running hardware-accelerated CRC32-C cryptographic signature
 * of the OrderBook to mathematically prove state determinism after a crash recovery.
 */
class StateHasher {
public:
    StateHasher() : current_hash_(0) {}

    /**
     * @brief Integrates a binary struct (like an Order or PriceLevel) into the running state hash.
     * Uses SSE4.2 hardware intrinsics to consume ~1-2ns on the hot path.
     */
    inline void mix(const void* data, size_t length) {
        current_hash_ = HardwareCRC32::compute(data, length, current_hash_);
    }

    /**
     * @brief Integrates a 64-bit integer (e.g., GSN, Timestamp) into the running state hash.
     */
    inline void mix64(uint64_t value) {
        current_hash_ = HardwareCRC32::compute(&value, sizeof(uint64_t), current_hash_);
    }

    /**
     * @brief Extracts the final mathematical signature of the engine state
     */
    [[nodiscard]] inline uint32_t get_hash() const {
        return current_hash_;
    }

    /**
     * @brief Resets the hash to zero (used when loading a new Snapshot)
     */
    inline void reset() {
        current_hash_ = 0;
    }

private:
    uint32_t current_hash_;
};

} // namespace hft::core
