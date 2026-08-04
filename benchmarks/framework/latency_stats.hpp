#pragma once
// benchmarks/framework/latency_stats.hpp
//
// Header-only LatencyStats utility.
//
// Collects raw nanosecond samples and computes:
//   min, max, mean, median, stddev, variance,
//   p50, p90, p95, p99, p99.9, p99.99
//
// Usage:
//   LatencyStats s;
//   s.record(sample_ns);
//   s.print_report("My Benchmark");

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <chrono>
#include <numeric>
#include <string>
#include <vector>

namespace hft::bench {

class LatencyStats {
public:
    explicit LatencyStats(size_t reserve_hint = 1'000'000) {
        samples_.reserve(reserve_hint);
    }

    // Record one raw nanosecond sample.
    inline void record(uint64_t ns) noexcept {
        samples_.push_back(ns);
    }

    // Merge another LatencyStats instance into this one (for post-join aggregation).
    void merge(const LatencyStats& other) {
        samples_.insert(samples_.end(), other.samples_.begin(), other.samples_.end());
    }

    // Clear all samples (reuse the object across runs).
    void reset() noexcept { samples_.clear(); }

    size_t count() const noexcept { return samples_.size(); }

    struct Report {
        uint64_t n;
        double   min_ns;
        double   max_ns;
        double   mean_ns;
        double   median_ns;
        double   stddev_ns;
        double   variance_ns;
        double   p50_ns;
        double   p90_ns;
        double   p95_ns;
        double   p99_ns;
        double   p999_ns;   // p99.9
        double   p9999_ns;  // p99.99
    };

    // Compute and return the report.
    // NOTE: Sorts the internal sample buffer in-place.
    Report compute() {
        assert(!samples_.empty() && "No samples recorded");
        std::sort(samples_.begin(), samples_.end());

        const size_t n = samples_.size();

        Report r{};
        r.n        = static_cast<uint64_t>(n);
        r.min_ns   = static_cast<double>(samples_.front());
        r.max_ns   = static_cast<double>(samples_.back());

        // Mean
        double sum = 0.0;
        for (auto v : samples_) sum += static_cast<double>(v);
        r.mean_ns = sum / static_cast<double>(n);

        // Variance and stddev (Welford-style, but a simple two-pass is fine
        // for offline analysis since we already have all samples).
        double sq_sum = 0.0;
        for (auto v : samples_) {
            double d = static_cast<double>(v) - r.mean_ns;
            sq_sum += d * d;
        }
        r.variance_ns = sq_sum / static_cast<double>(n);
        r.stddev_ns   = std::sqrt(r.variance_ns);

        // Median (p50)
        r.median_ns = percentile(50.0);
        r.p50_ns    = r.median_ns;
        r.p90_ns    = percentile(90.0);
        r.p95_ns    = percentile(95.0);
        r.p99_ns    = percentile(99.0);
        r.p999_ns   = percentile(99.9);
        r.p9999_ns  = percentile(99.99);

        return r;
    }

    // Print a formatted report to stdout.
    // Assumes compute() has been called, or calls it internally.
    void print_report(const std::string& label) {
        auto r = compute();
        const int W = 14;

        std::cout << "\n┌─────────────────────────────────────────────────────┐\n";
        std::cout << "│  " << label << "\n";
        std::cout << "│  N = " << r.n << " samples\n";
        std::cout << "├─────────────────────────────────────────────────────┤\n";
        std::cout << "│  " << std::left << std::setw(W) << "min"
                  << fmt_ns(r.min_ns) << "\n";
        std::cout << "│  " << std::setw(W) << "max"
                  << fmt_ns(r.max_ns) << "\n";
        std::cout << "│  " << std::setw(W) << "mean"
                  << fmt_ns(r.mean_ns) << "\n";
        std::cout << "│  " << std::setw(W) << "median (p50)"
                  << fmt_ns(r.median_ns) << "\n";
        std::cout << "│  " << std::setw(W) << "stddev"
                  << fmt_ns(r.stddev_ns) << "\n";
        std::cout << "│  " << std::setw(W) << "variance"
                  << std::fixed << std::setprecision(2) << r.variance_ns
                  << " ns²\n";
        std::cout << "├─────────────────────────────────────────────────────┤\n";
        std::cout << "│  " << std::setw(W) << "p50"  << fmt_ns(r.p50_ns)   << "\n";
        std::cout << "│  " << std::setw(W) << "p90"  << fmt_ns(r.p90_ns)   << "\n";
        std::cout << "│  " << std::setw(W) << "p95"  << fmt_ns(r.p95_ns)   << "\n";
        std::cout << "│  " << std::setw(W) << "p99"  << fmt_ns(r.p99_ns)   << "\n";
        std::cout << "│  " << std::setw(W) << "p99.9"  << fmt_ns(r.p999_ns)  << "\n";
        std::cout << "│  " << std::setw(W) << "p99.99" << fmt_ns(r.p9999_ns) << "\n";
        std::cout << "└─────────────────────────────────────────────────────┘\n";
        std::cout << std::flush;
    }

    // Emit as a single JSON object (for regression store).
    void print_json(const std::string& label, const std::string& commit = "") {
        auto r = compute();
        std::cout << "{"
                  << "\"benchmark\":\"" << label << "\""
                  << ",\"commit\":\"" << commit << "\""
                  << ",\"n\":"       << r.n
                  << ",\"min_ns\":"  << r.min_ns
                  << ",\"max_ns\":"  << r.max_ns
                  << ",\"mean_ns\":" << r.mean_ns
                  << ",\"stddev_ns\":" << r.stddev_ns
                  << ",\"variance_ns\":" << r.variance_ns
                  << ",\"p50_ns\":"  << r.p50_ns
                  << ",\"p90_ns\":"  << r.p90_ns
                  << ",\"p95_ns\":"  << r.p95_ns
                  << ",\"p99_ns\":"  << r.p99_ns
                  << ",\"p999_ns\":" << r.p999_ns
                  << ",\"p9999_ns\":" << r.p9999_ns
                  << "}\n";
    }

private:
    std::vector<uint64_t> samples_;

    // Nearest-rank percentile (already sorted).
    double percentile(double pct) const {
        if (samples_.empty()) return 0.0;
        double idx = (pct / 100.0) * static_cast<double>(samples_.size() - 1);
        size_t lo = static_cast<size_t>(idx);
        size_t hi = lo + 1;
        if (hi >= samples_.size()) return static_cast<double>(samples_.back());
        double frac = idx - static_cast<double>(lo);
        return static_cast<double>(samples_[lo]) * (1.0 - frac)
             + static_cast<double>(samples_[hi]) * frac;
    }

    static std::string fmt_ns(double ns) {
        char buf[64];
        if (ns >= 1'000'000.0) {
            std::snprintf(buf, sizeof(buf), "%.3f ms", ns / 1'000'000.0);
        } else if (ns >= 1'000.0) {
            std::snprintf(buf, sizeof(buf), "%.3f µs", ns / 1'000.0);
        } else {
            std::snprintf(buf, sizeof(buf), "%.2f ns", ns);
        }
        return std::string(buf);
    }
};

// ─────────────────────────────────────────────────────────────────────────────
// Timing helpers
// ─────────────────────────────────────────────────────────────────────────────

// High-resolution wall-clock timestamp in nanoseconds.
inline uint64_t now_ns() noexcept {
    using Clock = std::chrono::steady_clock;
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            Clock::now().time_since_epoch())
        .count());
}

// Scope-guard that records elapsed time into a LatencyStats on destruction.
struct ScopedSample {
    LatencyStats& stats;
    uint64_t      start;

    explicit ScopedSample(LatencyStats& s) noexcept
        : stats(s), start(now_ns()) {}

    ~ScopedSample() noexcept { stats.record(now_ns() - start); }
};

// Compiler barrier to prevent dead-code elimination
template <typename T>
inline void do_not_optimize(T&& val) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : "+r,m"(val) : : "memory");
#else
    volatile auto sink = val;
    (void)sink;
#endif
}

} // namespace hft::bench
