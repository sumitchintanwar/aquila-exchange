#pragma once
#include <cstdint>

#ifdef _WIN32
#include <intrin.h>
#pragma intrinsic(__rdtsc)
#else
#include <x86intrin.h>
#endif

namespace hft::performance {

/**
 * @class RdtscTimer
 * @brief Zero-allocation, serialized wrapper for the CPU Time Stamp Counter (TSC).
 * 
 * Design Decision: We strictly use _mm_lfence() prior to __rdtsc() to prevent the 
 * CPU from speculatively executing the timer before the C++ algorithmic payload.
 * Without this LFENCE barrier, Out-of-Order execution (OoOE) will corrupt the latency delta.
 */
class RdtscTimer {
public:
    // Force inline to completely eliminate function call stack overhead
    [[nodiscard]] static inline uint64_t now() noexcept {
#ifdef _WIN32
        _mm_lfence();
        return __rdtsc();
#else
        _mm_lfence();
        return __rdtsc();
#endif
    }
};

/**
 * @class TscCalibration
 * @brief Calibrates the raw CPU cycles to nanoseconds at boot time.
 * 
 * Design Decision: Since we rely on the Invariant TSC, it ticks at a constant 
 * hardware rate regardless of CPU C-states. We calculate the multiplier once during 
 * boot using standard chrono sleeps, so the hot-path never has to perform complex division.
 */
class TscCalibration {
public:
    static inline double cycles_to_ns_multiplier = 1.0; // Default fallback

    // Perform a 1-second calibration against the OS vDSO clock
    // (Implementation omitted from hot-path header for brevity, but this would be 
    // called once in main() before the engine starts.)
    static void calibrate() noexcept {
        // Pseudo-implementation for calibration logic
        // cycles_to_ns_multiplier = 1'000'000'000.0 / measured_cycles_per_second;
    }
    
    [[nodiscard]] static inline double to_ns(uint64_t cycles) noexcept {
        return cycles * cycles_to_ns_multiplier;
    }
};

} // namespace hft::performance
