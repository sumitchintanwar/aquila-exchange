#pragma once

/**
 * @brief Cross-platform Software Prefetching Macros
 * 
 * DESIGN DECISION: Hardware Prefetcher Override
 * Hardware prefetchers fail at pointer chasing (e.g. traversing linked lists).
 * This macro allows us to manually hint the CPU memory controller to pull 
 * the next cache line into the L1 cache before the CPU pipeline needs it.
 */

#if defined(__GNUC__) || defined(__clang__)
    // rw: 0 = read, 1 = write
    // locality: 0 = no locality (evict immediately after use), 3 = extreme locality (keep in all cache levels)
    #define HFT_PREFETCH(addr, rw, locality) __builtin_prefetch((const void*)(addr), (rw), (locality))
#elif defined(_MSC_VER)
    #include <intrin.h>
    // MSVC doesn't support the full rw/locality specifiers natively in a single intrinsic 
    // without advanced AVX512, but _MM_HINT_T0 keeps it in all cache levels (similar to locality 3).
    #define HFT_PREFETCH(addr, rw, locality) _mm_prefetch(reinterpret_cast<const char*>(addr), _MM_HINT_T0)
#else
    // Fallback for unsupported compilers (do nothing)
    #define HFT_PREFETCH(addr, rw, locality)
#endif
