// benchmarks/system/bench_allocator_pressure.cpp
//
// Allocator Hierarchy & Cache Pressure Benchmark
//
// Evaluates SlabAllocator performance when the active order working set
// substantially exceeds the Last Level Cache (LLC) capacity:
//   - Working set: 4,000,000 orders × 64 bytes = 256 MB (>> typical 8-24MB LLC)
//   - Phase 1: Sequential Allocation & Cold RAM Faulting
//   - Phase 2: High-Churn Random Eviction & Reallocation (cache thrashing)
//   - Phase 3: Spatial Locality Compaction Impact (before vs after compact())

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <algorithm>
#include <iomanip>
#include <iostream>
#include <memory>
#include <random>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

constexpr size_t POOL_CAPACITY = 4'200'000;
constexpr size_t WORKING_SET   = 4'000'000;
constexpr size_t CHURN_OPS     = 1'000'000;

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Allocator Cache Pressure Bench    ║\n";
    std::cout << "║  Working Set: 256 MB (4,000,000 orders > LLC Cache)  ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n\n";

    auto slab = std::make_unique<SlabAllocator<Order, POOL_CAPACITY>>();
    std::vector<Order*> live_orders(WORKING_SET, nullptr);

    // ─────────────────────────────────────────────────────────────────────────
    // Phase 1: Cold Sequential Allocation (Cold RAM faulting across 256MB)
    // ─────────────────────────────────────────────────────────────────────────
    std::cout << "=== Phase 1: Sequential Allocation Across 256 MB Working Set ===\n";
    LatencyStats stat_seq(WORKING_SET);

    for (size_t i = 0; i < WORKING_SET; ++i) {
        uint64_t t0 = now_ns();
        Order* o = slab->allocate();
        o->order_id = i;
        o->price_index = 5000 + static_cast<uint32_t>(i % 1000);
        o->quantity = 100;
        o->side = Side::BUY;
        do_not_optimize(o);
        uint64_t t1 = now_ns();

        live_orders[i] = o;
        stat_seq.record(t1 - t0);
    }
    stat_seq.print_report("Phase 1: 4M Sequential Allocations (Cold RAM)");

    // ─────────────────────────────────────────────────────────────────────────
    // Phase 2: Randomized Eviction & Reallocation Under Full Cache Thrashing
    // ─────────────────────────────────────────────────────────────────────────
    std::cout << "\n=== Phase 2: Random Eviction & Reallocation (LLC Thrashing) ===\n";
    std::mt19937_64 rng(1337);
    std::uniform_int_distribution<size_t> dist(0, WORKING_SET - 1);

    LatencyStats stat_dealloc(CHURN_OPS);
    LatencyStats stat_realloc(CHURN_OPS);

    for (size_t i = 0; i < CHURN_OPS; ++i) {
        size_t target_idx = dist(rng);
        Order* victim = live_orders[target_idx];

        // Measure deallocation
        uint64_t t0 = now_ns();
        slab->deallocate(victim);
        uint64_t t1 = now_ns();
        stat_dealloc.record(t1 - t0);

        // Measure reallocation from fragmented free-list
        uint64_t t2 = now_ns();
        Order* new_ord = slab->allocate();
        new_ord->order_id = WORKING_SET + i;
        new_ord->price_index = 5000 + static_cast<uint32_t>(i % 1000);
        new_ord->quantity = 100;
        new_ord->side = Side::BUY;
        do_not_optimize(new_ord);
        uint64_t t3 = now_ns();
        stat_realloc.record(t3 - t2);

        live_orders[target_idx] = new_ord;
    }
    stat_dealloc.print_report("Phase 2A: 1M Random Deallocations (LLC Miss)");
    stat_realloc.print_report("Phase 2B: 1M Reallocations (Fragmented List)");

    // ─────────────────────────────────────────────────────────────────────────
    // Phase 3: Allocator Compaction Recovery
    // ─────────────────────────────────────────────────────────────────────────
    std::cout << "\n=== Phase 3: Spatial Locality Compaction Impact ===\n";
    // Evict 500k orders to create fragmented holes in the slab
    for (size_t i = 0; i < 500'000; ++i) {
        slab->deallocate(live_orders[i * 2]);
        live_orders[i * 2] = nullptr;
    }

    uint64_t t_comp_start = now_ns();
    slab->compact();
    uint64_t t_comp_elapsed = now_ns() - t_comp_start;
    std::cout << "  compact() 500,000 free nodes elapsed: "
              << std::fixed << std::setprecision(2) << static_cast<double>(t_comp_elapsed) / 1e6 << " ms\n";

    // Allocate 500k into newly compacted ascending free list
    LatencyStats stat_post_comp(500'000);
    for (size_t i = 0; i < 500'000; ++i) {
        uint64_t t0 = now_ns();
        Order* o = slab->allocate();
        do_not_optimize(o);
        uint64_t t1 = now_ns();
        live_orders[i * 2] = o;
        stat_post_comp.record(t1 - t0);
    }
    stat_post_comp.print_report("Phase 3: Post-Compaction Allocations (Restored Locality)");

    return 0;
}
