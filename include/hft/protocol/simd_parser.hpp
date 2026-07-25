#pragma once

#include <cstdint>
#include <cstddef>

#ifdef _WIN32
#include <intrin.h>
#else
#include <x86intrin.h> // Includes immintrin.h
#endif

namespace hft::core::simd {

/**
 * @brief Runtime CPU feature detection for AVX2.
 */
inline bool cpu_supports_avx2() {
#ifdef _WIN32
    int cpuInfo[4];
    // Check if max supported CPUID leaf >= 7
    __cpuid(cpuInfo, 0);
    if (cpuInfo[0] >= 7) {
        // Leaf 7, Sub-leaf 0
        __cpuidex(cpuInfo, 7, 0);
        // Bit 5 of EBX indicates AVX2 support
        return (cpuInfo[1] & (1 << 5)) != 0;
    }
    return false;
#else
    return __builtin_cpu_supports("avx2") > 0;
#endif
}

/**
 * @brief Scalar fallback for finding a delimiter in a byte buffer.
 * O(N) complexity.
 * 
 * @return The index of the delimiter, or -1 if not found.
 */
inline int64_t find_delimiter_scalar(const uint8_t* buffer, size_t length, uint8_t delimiter) {
    for (size_t i = 0; i < length; ++i) {
        if (buffer[i] == delimiter) [[unlikely]] {
            return static_cast<int64_t>(i);
        }
    }
    return -1;
}

#if defined(__AVX2__) || defined(_MSC_VER)
/**
 * @brief AVX2 accelerated delimiter search.
 * Processes 32 bytes simultaneously.
 * 
 * @return The index of the delimiter, or -1 if not found.
 */
inline int64_t find_delimiter_avx2(const uint8_t* buffer, size_t length, uint8_t delimiter) {
    size_t i = 0;
    
    // Broadcast the 8-bit delimiter to all 32 lanes of the YMM register
    __m256i v_delimiter = _mm256_set1_epi8(delimiter);

    // Process in 32-byte chunks
    for (; i + 32 <= length; i += 32) {
        // Load 32 bytes from memory (unaligned is fine on modern x86)
        __m256i v_data = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(buffer + i));
        
        // Compare each byte against the delimiter
        // If match, lane becomes 0xFF. If not, lane becomes 0x00.
        __m256i v_cmp = _mm256_cmpeq_epi8(v_data, v_delimiter);
        
        // Extract the MSB of each 8-bit lane into a 32-bit integer mask
        int mask = _mm256_movemask_epi8(v_cmp);

        if (mask != 0) [[unlikely]] {
            // Found it! Use Count Trailing Zeros (tzcnt/bsf) to find exact index
#ifdef _WIN32
            unsigned long trailing_zero;
            _BitScanForward(&trailing_zero, mask);
            return i + trailing_zero;
#else
            return i + __builtin_ctz(mask);
#endif
        }
    }

    // Scalar fallback for the remaining <32 bytes (the tail)
    for (; i < length; ++i) {
        if (buffer[i] == delimiter) [[unlikely]] {
            return static_cast<int64_t>(i);
        }
    }

    return -1;
}
#endif

/**
 * @brief Dynamic dispatcher for delimiter search.
 * Uses AVX2 if supported, otherwise falls back to scalar.
 */
inline int64_t find_delimiter(const uint8_t* buffer, size_t length, uint8_t delimiter) {
    // A static boolean ensures we only call the slow CPUID instruction once per application lifetime.
    static const bool has_avx2 = cpu_supports_avx2();

#if defined(__AVX2__) || defined(_MSC_VER)
    if (has_avx2) [[likely]] {
        return find_delimiter_avx2(buffer, length, delimiter);
    }
#endif
    
    return find_delimiter_scalar(buffer, length, delimiter);
}

} // namespace hft::core::simd
