#pragma once
// benchmarks/regression/bench_regression_store.hpp
//
// Header-only regression history store.
//
// Writes benchmark results as JSON lines to docs/metrics/regression_history.jsonl.
// Each line is one self-contained JSON object embedding:
//
//   Hardware context: cpu_model, microarch, compiler, flags, kernel, smt,
//                     freq_governor, numa, hugepages
//   Run metadata:     timestamp, commit, branch
//   Benchmark data:   name, n, tput_ops_s,
//                     min/max/mean/median/stddev/variance/p50–p99.99 (ns)
//
// Usage:
//   RegressionStore store("docs/metrics/regression_history.jsonl");
//   store.record("bench_e2e_pipeline", stats);
//
// The file is opened in append mode so entries accumulate across runs.
// Git-tracking the file gives a full performance timeline per commit.

#include "../framework/latency_stats.hpp"
#include "../framework/hardware_context.hpp"

#include <array>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <string>

#ifdef _WIN32
#define popen  _popen
#define pclose _pclose
#endif

namespace hft::bench::regression {

// ─────────────────────────────────────────────────────────────────────────────
// Git helpers (best-effort; return empty string on failure)
// ─────────────────────────────────────────────────────────────────────────────

inline std::string git_commit_hash() {
    FILE* pipe = popen("git rev-parse --short HEAD 2>/dev/null", "r");
    if (!pipe) return "";
    std::array<char, 32> buf{};
    std::string result;
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe)) {
        result += buf.data();
    }
    pclose(pipe);
    // Strip trailing newline
    if (!result.empty() && result.back() == '\n') result.pop_back();
    return result;
}

inline std::string git_branch() {
    FILE* pipe = popen("git rev-parse --abbrev-ref HEAD 2>/dev/null", "r");
    if (!pipe) return "";
    std::array<char, 64> buf{};
    std::string result;
    while (std::fgets(buf.data(), static_cast<int>(buf.size()), pipe)) {
        result += buf.data();
    }
    pclose(pipe);
    if (!result.empty() && result.back() == '\n') result.pop_back();
    return result;
}

inline std::string iso8601_now() {
    auto now_tp = std::chrono::system_clock::now();
    std::time_t now_t = std::chrono::system_clock::to_time_t(now_tp);
    std::array<char, 32> buf{};
    std::strftime(buf.data(), buf.size(), "%Y-%m-%dT%H:%M:%SZ", std::gmtime(&now_t));
    return std::string(buf.data());
}

// ─────────────────────────────────────────────────────────────────────────────
// RegressionStore
// ─────────────────────────────────────────────────────────────────────────────

class RegressionStore {
public:
    explicit RegressionStore(const std::string& path)
        : path_(path), commit_(git_commit_hash()), branch_(git_branch()),
          hw_(get_hardware_context()), hw_json_(hardware_context_to_json(hw_)) {
        out_.open(path_, std::ios::app);
        if (!out_.is_open()) {
            std::cerr << "[RegressionStore] WARNING: could not open " << path_ << "\n";
        }
    }

    // Record a completed LatencyStats run under the given benchmark name.
    // Every record includes the full hardware context so results are always
    // self-contained and reproducible on a different machine.
    void record(const std::string& benchmark_name, LatencyStats& stats,
                size_t throughput_ops_per_sec = 0) {
        if (!out_.is_open()) return;

        auto rpt = stats.compute();
        auto ts  = iso8601_now();

        // Strip trailing '}' from hw_json_ and continue the object inline
        std::string hw_prefix = hw_json_.substr(0, hw_json_.size() - 1); // remove trailing }

        out_ << hw_prefix                                    // hardware fields
             << ",\"ts\":\""         << ts        << "\""
             << ",\"commit\":\""     << commit_   << "\""
             << ",\"branch\":\""     << branch_   << "\""
             << ",\"benchmark\":\""  << benchmark_name << "\""
             << ",\"n\":"            << rpt.n
             << ",\"tput_ops_s\":"   << throughput_ops_per_sec
             << ",\"min_ns\":"       << rpt.min_ns
             << ",\"max_ns\":"       << rpt.max_ns
             << ",\"mean_ns\":"      << rpt.mean_ns
             << ",\"median_ns\":"    << rpt.median_ns
             << ",\"stddev_ns\":"    << rpt.stddev_ns
             << ",\"variance_ns\":"  << rpt.variance_ns
             << ",\"p50_ns\":"       << rpt.p50_ns
             << ",\"p90_ns\":"       << rpt.p90_ns
             << ",\"p95_ns\":"       << rpt.p95_ns
             << ",\"p99_ns\":"       << rpt.p99_ns
             << ",\"p999_ns\":"      << rpt.p999_ns
             << ",\"p9999_ns\":"     << rpt.p9999_ns
             << "}\n";
        out_.flush();
    }

    const std::string& commit() const { return commit_; }
    const std::string& branch() const { return branch_; }

private:
    std::string   path_;
    std::string   commit_;
    std::string   branch_;
    std::ofstream out_;
    HardwareContext hw_;
    std::string hw_json_;
};

} // namespace hft::bench::regression
