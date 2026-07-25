#pragma once
#include <hft/diagnostics/hdr_histogram.hpp>

namespace hft::performance {

/**
 * @struct TelemetryTracker
 * @brief Centralized structure mapping granular engine boundaries.
 * 
 * Design Decision: To prevent "False Sharing" (where thread A writing to parser_latency
 * causes thread B's L1 cache to invalidate because matcher_latency is on the same 64-byte 
 * cache line), we enforce alignas(64) on every histogram object. 
 */
struct TelemetryTracker {
    alignas(64) HdrHistogram gateway_latency;
    alignas(64) HdrHistogram parser_latency;
    alignas(64) HdrHistogram sequencer_latency;
    alignas(64) HdrHistogram matcher_latency;
    alignas(64) HdrHistogram publisher_latency;
    alignas(64) HdrHistogram total_e2e_latency;
};

// Global or thread-local instance to be used by the engine during macrobenchmarks
extern thread_local TelemetryTracker g_tracker;

} // namespace hft::performance
