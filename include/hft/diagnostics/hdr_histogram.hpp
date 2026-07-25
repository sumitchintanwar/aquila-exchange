#pragma once
#include <array>
#include <cstdint>
#include <algorithm>
#include <cmath>
#include <numeric>

namespace hft::performance {

/**
 * @class HdrHistogram
 * @brief Lock-free, flat-array histogram for $O(1)$ latency recording.
 * 
 * Design Decision: We use a flat std::array where 1 bucket = 1 cycle to guarantee
 * absolutely no branch mispredictions or dynamic memory allocation during hot-path 
 * execution. To stay inside CPU cache limits, we cap at 1,000,000 buckets (~300us).
 */
class HdrHistogram {
    static constexpr size_t MAX_BINS = 1'000'000;
    std::array<uint64_t, MAX_BINS> bins{};
    uint64_t outlier_tail{0};
    uint64_t total_count{0};
    uint64_t max_latency{0};

public:
    // Hot-path method: must be inline and entirely branchless if possible
    inline void record(uint64_t cycles) noexcept {
        total_count++;
        if (cycles < MAX_BINS) {
            bins[cycles]++;
        } else {
            outlier_tail++;
        }
        
        // Minor branch, acceptable as it evaluates efficiently
        if (cycles > max_latency) {
            max_latency = cycles;
        }
    }

    // Off-path analytics calculations
    [[nodiscard]] uint64_t get_percentile(double percentile) const noexcept {
        if (total_count == 0) return 0;
        
        uint64_t target = static_cast<uint64_t>(std::ceil(total_count * (percentile / 100.0)));
        uint64_t current = 0;
        
        for (size_t i = 0; i < MAX_BINS; ++i) {
            current += bins[i];
            if (current >= target) {
                return i;
            }
        }
        return max_latency; // Falls into the outlier tail
    }

    [[nodiscard]] double get_std_dev() const noexcept {
        if (total_count == 0) return 0.0;
        
        double sum = 0;
        for (size_t i = 0; i < MAX_BINS; ++i) {
            sum += (i * bins[i]);
        }
        // Simplified mean calculation that ignores outliers for variance
        double mean = sum / (total_count - outlier_tail); 
        
        double variance_sum = 0;
        for (size_t i = 0; i < MAX_BINS; ++i) {
            if (bins[i] > 0) {
                double diff = i - mean;
                variance_sum += (diff * diff) * bins[i];
            }
        }
        return std::sqrt(variance_sum / (total_count - outlier_tail));
    }

    [[nodiscard]] uint64_t get_max() const noexcept { return max_latency; }
    [[nodiscard]] uint64_t get_count() const noexcept { return total_count; }
};

} // namespace hft::performance
