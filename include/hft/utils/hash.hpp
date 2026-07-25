#pragma once
#include <cstdint>
#include <cstddef>

namespace hft::core {

// FNV-1a 32-bit Hash
constexpr uint32_t fnv1a_32(const uint8_t* data, size_t length) {
    uint32_t hash = 0x811c9dc5;
    for (size_t i = 0; i < length; ++i) {
        hash ^= data[i];
        hash *= 0x01000193;
    }
    return hash;
}

// Stateful FNV-1a 32-bit Hash (for iterative hashing of price levels)
class StateHasher {
public:
    void update(const void* data, size_t length) {
        const uint8_t* ptr = static_cast<const uint8_t*>(data);
        for (size_t i = 0; i < length; ++i) {
            hash_ ^= ptr[i];
            hash_ *= 0x01000193;
        }
    }
    
    void update_u32(uint32_t val) { update(&val, sizeof(val)); }
    void update_u64(uint64_t val) { update(&val, sizeof(val)); }
    
    uint32_t get() const { return hash_; }
    void reset() { hash_ = 0x811c9dc5; }
    
private:
    uint32_t hash_ = 0x811c9dc5;
};

} // namespace hft::core
