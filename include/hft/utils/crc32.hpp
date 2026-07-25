#pragma once

#include <cstdint>
#include <cstddef>

#ifdef _WIN32
#include <nmmintrin.h> // For _mm_crc32_u64 and _mm_crc32_u8
#else
#include <x86intrin.h>
#endif

namespace hft::core {

/**
 * @brief Hardware-accelerated CRC32-C (Castagnoli) checksum utility.
 * Uses SSE4.2 intrinsics to compute hashes at ~1ns per 8 bytes.
 */
class HardwareCRC32 {
public:
    static uint32_t compute(const void* data, size_t length, uint32_t seed = 0) {
        uint32_t crc = seed;
        const uint8_t* ptr = static_cast<const uint8_t*>(data);
        
        // Process in 8-byte chunks for maximum throughput
        while (length >= 8) {
            uint64_t chunk = *reinterpret_cast<const uint64_t*>(ptr);
#ifdef _WIN32
            // MSVC intrinsics map slightly differently, usually returning uint64_t for the 64-bit version
            // However, _mm_crc32_u64 returns uint64_t, but the result fits in uint32_t.
            crc = static_cast<uint32_t>(_mm_crc32_u64(crc, chunk));
#else
            crc = static_cast<uint32_t>(_mm_crc32_u64(crc, chunk));
#endif
            ptr += 8;
            length -= 8;
        }
        
        // Process remaining bytes
        while (length > 0) {
            crc = _mm_crc32_u8(crc, *ptr);
            ptr++;
            length--;
        }
        
        return crc;
    }
};

} // namespace hft::core
