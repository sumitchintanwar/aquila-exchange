#pragma once

#include <cstdint>
#include <thread>

#ifdef _WIN32
#include <intrin.h>
#else
#include <emmintrin.h>
#endif

namespace hft::core {

/**
 * @brief Cross-platform hardware pause.
 * Hints to the CPU that this is a spin-loop, dropping power consumption, 
 * unblocking hyper-threads, and preventing memory bus flooding.
 */
inline void cpu_pause() {
#ifdef _WIN32
    _mm_pause();
#else
    __builtin_ia32_pause();
#endif
}

/**
 * @brief Available OS scheduler override strategies.
 */
enum class SpinPolicy {
    HOT_PATH,           // Infinite _mm_pause (100% CPU, ~1ns latency)
    EXPONENTIAL_BACKOFF,// Scaling _mm_pause (100% CPU, reduced bus contention, ~10ns jitter)
    HYBRID_YIELD        // _mm_pause fallback to OS yield (~0% CPU, >1000ns latency)
};

/**
 * @brief Configurable CPU polling engine.
 */
class AdaptiveSpinner {
public:
    explicit AdaptiveSpinner(SpinPolicy policy, uint32_t spin_threshold = 10000) 
        : policy_(policy), 
          threshold_(spin_threshold), 
          counter_(0), 
          backoff_count_(1) 
    {}

    /**
     * @brief Execute a single iteration of the polling strategy.
     * Call this inside a `while (!ready)` loop.
     */
    void spin() {
        switch (policy_) {
            case SpinPolicy::HOT_PATH:
                // Pure hardware pause. Zero OS intervention.
                cpu_pause();
                break;

            case SpinPolicy::EXPONENTIAL_BACKOFF:
                // Fire a block of pauses
                for (uint32_t i = 0; i < backoff_count_; ++i) {
                    cpu_pause();
                }
                // Double the pause block for the next failure (up to a limit)
                if (backoff_count_ < 1024) {
                    backoff_count_ <<= 1;
                }
                break;

            case SpinPolicy::HYBRID_YIELD:
                if (counter_ < threshold_) {
                    cpu_pause();
                    counter_++;
                } else {
                    // Surrender the CPU slice to the OS scheduler.
                    // WARNING: This incurs a catastrophic 1-3 microsecond context switch.
                    std::this_thread::yield();
                    // Optional: reset counter to spin again after waking up
                    // counter_ = 0; 
                }
                break;
        }
    }

    /**
     * @brief Reset the internal state (call when data is successfully found).
     */
    void reset() {
        counter_ = 0;
        backoff_count_ = 1;
    }

private:
    SpinPolicy policy_;
    uint32_t threshold_;
    uint32_t counter_;
    uint32_t backoff_count_;
};

} // namespace hft::core
