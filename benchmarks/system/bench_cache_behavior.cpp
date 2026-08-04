// benchmarks/system/bench_cache_behavior.cpp
//
// Level 2 — Cache Behavior Measurement
//
// Collects MEASURED hardware performance counter data for the order book
// hot path:
//   - L1 data cache misses
//   - L2 cache misses
//   - Last-level cache (LLC) misses
//   - DTLB (data TLB) misses
//   - ITLB (instruction TLB) misses
//   - IPC (instructions per cycle)
//   - Branch misses
//   - CPU cycles
//   - Instructions retired
//
// PLATFORM SUPPORT:
//   Linux: Uses perf_event_open(2) to read hardware PMU counters directly.
//   Other: Counter collection is skipped; workload still runs for timing.
//
// NOTE: All values reported here are MEASURED on the benchmark platform.
// No projected or estimated figures are included.
//
// To run on Linux you may need:
//   sudo sysctl -w kernel.perf_event_paranoid=0
//   numactl --cpunodebind=0 --membind=0 ./bench_cache_behavior

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <functional>
#include <chrono>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#ifdef __linux__
#include <asm/unistd.h>
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <cerrno>
#include <cstdio>
#endif

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// perf_event_open wrapper (Linux only)
// ─────────────────────────────────────────────────────────────────────────────

#ifdef __linux__

static long perf_event_open(struct perf_event_attr* hw_event, pid_t pid,
                             int cpu, int group_fd, unsigned long flags) {
    return syscall(__NR_perf_event_open, hw_event, pid, cpu, group_fd, flags);
}

struct PerfCounter {
    int    fd{-1};
    uint64_t config;
    uint32_t type;
    const char* name;

    bool open() {
        struct perf_event_attr pe{};
        pe.type           = type;
        pe.size           = sizeof(pe);
        pe.config         = config;
        pe.disabled       = 1;
        pe.exclude_kernel = 1;
        pe.exclude_hv     = 1;

        fd = static_cast<int>(perf_event_open(&pe, 0, -1, -1, 0));
        return fd >= 0;
    }

    void reset_and_enable() {
        if (fd >= 0) {
            ioctl(fd, PERF_EVENT_IOC_RESET,  0);
            ioctl(fd, PERF_EVENT_IOC_ENABLE, 0);
        }
    }

    void disable() {
        if (fd >= 0) ioctl(fd, PERF_EVENT_IOC_DISABLE, 0);
    }

    uint64_t read_value() {
        uint64_t val = 0;
        if (fd >= 0) {
            ssize_t rc = ::read(fd, &val, sizeof(val));
            (void)rc;
        }
        return val;
    }

    void close_fd() {
        if (fd >= 0) { close(fd); fd = -1; }
    }
};

static void collect_counters(const std::string& label, size_t n_ops,
                              const std::function<void()>& workload) {
    // Hardware events to measure
    struct CounterDef { uint32_t type; uint64_t config; const char* name; };
    static const CounterDef DEFS[] = {
        {PERF_TYPE_HARDWARE, PERF_COUNT_HW_CPU_CYCLES,             "CPU cycles"},
        {PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS,           "Instructions"},
        {PERF_TYPE_HARDWARE, PERF_COUNT_HW_CACHE_MISSES,           "LLC misses"},
        {PERF_TYPE_HARDWARE, PERF_COUNT_HW_BRANCH_MISSES,          "Branch misses"},
        {PERF_TYPE_HW_CACHE,
            (PERF_COUNT_HW_CACHE_L1D) |
            (PERF_COUNT_HW_CACHE_OP_READ << 8) |
            (PERF_COUNT_HW_CACHE_RESULT_MISS << 16),               "L1D misses"},
        {PERF_TYPE_HW_CACHE,
            (PERF_COUNT_HW_CACHE_LL) |
            (PERF_COUNT_HW_CACHE_OP_READ << 8) |
            (PERF_COUNT_HW_CACHE_RESULT_MISS << 16),               "L2/LLC read misses"},
        {PERF_TYPE_HW_CACHE,
            (PERF_COUNT_HW_CACHE_DTLB) |
            (PERF_COUNT_HW_CACHE_OP_READ << 8) |
            (PERF_COUNT_HW_CACHE_RESULT_MISS << 16),               "DTLB misses"},
        {PERF_TYPE_HW_CACHE,
            (PERF_COUNT_HW_CACHE_ITLB) |
            (PERF_COUNT_HW_CACHE_OP_READ << 8) |
            (PERF_COUNT_HW_CACHE_RESULT_MISS << 16),               "ITLB misses"},
    };

    constexpr size_t N_CTR = sizeof(DEFS) / sizeof(DEFS[0]);
    PerfCounter ctrs[N_CTR];
    size_t opened = 0;

    for (size_t i = 0; i < N_CTR; ++i) {
        ctrs[i].type   = DEFS[i].type;
        ctrs[i].config = DEFS[i].config;
        ctrs[i].name   = DEFS[i].name;
        if (ctrs[i].open()) ++opened;
    }

    if (opened == 0) {
        std::cout << "  [WARNING] No perf counters could be opened. "
                     "Check kernel.perf_event_paranoid.\n";
    }

    for (size_t i = 0; i < N_CTR; ++i) ctrs[i].reset_and_enable();
    workload();
    for (size_t i = 0; i < N_CTR; ++i) ctrs[i].disable();

    uint64_t cycles  = ctrs[0].read_value();
    uint64_t instrs  = ctrs[1].read_value();
    double   ipc     = (cycles > 0) ? static_cast<double>(instrs) / cycles : 0.0;

    std::cout << "\n=== Measured Hardware Counters: " << label << " ===\n";
    std::cout << "  Operations:       " << n_ops << "\n";
    for (size_t i = 0; i < N_CTR; ++i) {
        uint64_t val = ctrs[i].read_value();
        std::cout << "  " << std::left << std::setw(24) << ctrs[i].name
                  << val
                  << " (" << std::fixed << std::setprecision(2)
                  << static_cast<double>(val) / static_cast<double>(n_ops)
                  << " per op)\n";
    }
    if (cycles > 0) {
        std::cout << "  IPC (instructions/cycle): "
                  << std::fixed << std::setprecision(3) << ipc << "\n";
    }

    for (size_t i = 0; i < N_CTR; ++i) ctrs[i].close_fd();
}

#else // Non-Linux

static void collect_counters(const std::string& label, size_t,
                              const std::function<void()>& workload) {
    std::cout << "\n=== Hardware Counter Collection: " << label << " ===\n";
    std::cout << "  [SKIP] perf_event_open is Linux-only.\n";
    std::cout << "  On Linux, run with: sudo sysctl -w kernel.perf_event_paranoid=0\n";
    workload();
}

#endif

// ─────────────────────────────────────────────────────────────────────────────
// Workloads
// ─────────────────────────────────────────────────────────────────────────────

static void bench_hot_path_counters() {
    constexpr size_t N = 1'000'000;
    auto slab = std::make_unique<SlabAllocator<Order, N + 100>>();
    auto bids = std::make_unique<OrderBookSide<100'000, Side::BUY>>();

    // Pre-allocate orders
    std::vector<Order*> orders(N);
    for (size_t i = 0; i < N; ++i) {
        orders[i] = slab->allocate();
        orders[i]->order_id   = i;
        orders[i]->client_id  = 1;
        orders[i]->price_index = 5000 + static_cast<uint32_t>(i % 1000);
        orders[i]->quantity   = 100;
        orders[i]->side       = Side::BUY;
    }

    // Warm up
    for (size_t i = 0; i < 10'000; ++i) bids->insert(orders[i]);
    for (size_t i = 0; i < 10'000; ++i) bids->cancel(orders[i]);

    // Measure insert hot path
    collect_counters("OrderBook Insert (1M ops)", N, [&]() {
        for (size_t i = 0; i < N; ++i) bids->insert(orders[i]);
    });

    // Measure cancel hot path
    collect_counters("OrderBook Cancel (1M ops)", N, [&]() {
        for (size_t i = 0; i < N; ++i) bids->cancel(orders[i]);
    });
}

static void bench_matching_counters() {
    constexpr size_t N = 500'000;
    auto slab  = std::make_unique<SlabAllocator<Order, N + 100>>();
    auto bids  = std::make_unique<OrderBookSide<100'000, Side::BUY>>();

    for (size_t i = 0; i < N; ++i) {
        Order* o = slab->allocate();
        o->order_id   = i; o->client_id = 1;
        o->price_index = 5000 + static_cast<uint32_t>(i % 1000);
        o->quantity   = 10'000;
        o->side       = Side::BUY;
        bids->insert(o);
    }

    constexpr size_t N_MATCH = 1'000;
    collect_counters("OrderBook Match/Sweep (500K resting)", N_MATCH, [&]() {
        for (size_t i = 0; i < N_MATCH; ++i) {
            bids->match(100, 5000 + static_cast<uint32_t>(i % 1000));
        }
    });
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Cache Behavior Benchmark  ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  All counters below are MEASURED values.\n";
    std::cout << "  No projections or estimates are presented.\n";

    bench_hot_path_counters();
    bench_matching_counters();

    return 0;
}
