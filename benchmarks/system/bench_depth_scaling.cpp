// benchmarks/system/bench_depth_scaling.cpp
//
// Level 2 — Price Level and Order Depth Scaling Benchmark
//
// Two axes of scaling:
//
//   A. Price level scaling — vary the number of distinct price levels that
//      are active in the book (10, 100, 1K, 10K).
//      Each level has a fixed depth of 100 orders.
//
//   B. Order depth scaling — vary the number of orders queued at each price
//      level (10, 100, 1K, 10K, 100K).
//      Fixed at 100 active price levels.
//
// For each configuration we benchmark:
//   - Insert latency
//   - Cancel latency (O(1) intrusive-pointer unlink)
//   - Match (aggressive sweep) latency
//
// Full tail statistics reported for every measurement.

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <iomanip>
#include <iostream>
#include <memory>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

constexpr size_t MAX_TICKS = 200'000;

// ─────────────────────────────────────────────────────────────────────────────
// Helpers
// ─────────────────────────────────────────────────────────────────────────────

using Book = OrderBookSide<MAX_TICKS, Side::BUY>;

// ─────────────────────────────────────────────────────────────────────────────
// A. Price level scaling
// ─────────────────────────────────────────────────────────────────────────────

static void bench_price_level_scaling() {
    std::cout << "\n=== A. Price Level Scaling (depth=100 per level) ===\n";

    constexpr size_t DEPTH_PER_LEVEL = 100;
    constexpr size_t POOL_CAP        = 110'000;   // levels * depth + headroom

    for (size_t n_levels : {10UL, 100UL, 1'000UL, 10'000UL}) {
        size_t total = n_levels * DEPTH_PER_LEVEL;
        if (total > POOL_CAP) {
            std::cout << "  price_levels=" << n_levels << "  (skipped: exceeds static pool cap)\n";
            continue;
        }
        
        auto slab = std::make_unique<SlabAllocator<Order, POOL_CAP>>();
        auto book = std::make_unique<Book>();

        std::vector<Order*> orders;
        orders.reserve(total);

        // Pre-build all orders
        for (size_t lvl = 0; lvl < n_levels; ++lvl) {
            for (size_t d = 0; d < DEPTH_PER_LEVEL; ++d) {
                Order* o = slab->allocate();
                o->order_id   = lvl * DEPTH_PER_LEVEL + d;
                o->client_id  = 1;
                o->price_index = 1000 + static_cast<uint32_t>(lvl) * 2; // spread apart
                o->quantity   = 100;
                o->side       = Side::BUY;
                orders.push_back(o);
            }
        }

        // Insert benchmark
        LatencyStats ins(total), can(total);
        for (auto* o : orders) {
            uint64_t t0 = now_ns();
            book->insert(o);
            ins.record(now_ns() - t0);
        }

        // Cancel benchmark
        for (auto* o : orders) {
            uint64_t t0 = now_ns();
            book->cancel(o);
            can.record(now_ns() - t0);
        }

        auto ri = ins.compute();
        auto rc = can.compute();
        std::cout << "\n  price_levels=" << std::setw(6) << n_levels
                  << "  total_orders=" << total << "\n";
        std::cout << "  Insert  p50=" << std::fixed << std::setprecision(1)
                  << ri.p50_ns << "ns  p99=" << ri.p99_ns
                  << "ns  p99.9=" << ri.p999_ns << "ns\n";
        std::cout << "  Cancel  p50=" << rc.p50_ns << "ns  p99=" << rc.p99_ns
                  << "ns  p99.9=" << rc.p999_ns << "ns\n";
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// B. Order depth scaling
// ─────────────────────────────────────────────────────────────────────────────

static void bench_order_depth_scaling() {
    std::cout << "\n=== B. Order Depth Scaling (100 price levels fixed) ===\n";

    constexpr size_t N_LEVELS = 100;
    constexpr size_t POOL_CAP = 110'000;

    for (size_t depth : {10UL, 100UL, 1'000UL, 10'000UL, 100'000UL}) {
        if (depth * N_LEVELS > POOL_CAP) {
            // Scale the pool dynamically — use a heap-allocated dummy to report
            std::cout << "  depth=" << depth << "  (skipped: exceeds static pool cap)\n";
            continue;
        }

        auto slab = std::make_unique<SlabAllocator<Order, POOL_CAP>>();
        auto book = std::make_unique<Book>();

        size_t total = N_LEVELS * depth;
        std::vector<Order*> orders;
        orders.reserve(total);

        for (size_t lvl = 0; lvl < N_LEVELS; ++lvl) {
            for (size_t d = 0; d < depth; ++d) {
                Order* o = slab->allocate();
                o->order_id   = lvl * depth + d;
                o->client_id  = 1;
                o->price_index = 1000 + static_cast<uint32_t>(lvl);
                o->quantity   = 100;
                o->side       = Side::BUY;
                orders.push_back(o);
            }
        }

        LatencyStats ins(total), can(total), mat(N_LEVELS);

        // Insert
        for (auto* o : orders) {
            uint64_t t0 = now_ns();
            book->insert(o);
            ins.record(now_ns() - t0);
        }

        // Match (sweep one full price level per iteration)
        for (size_t lvl = 0; lvl < N_LEVELS; ++lvl) {
            uint64_t t0 = now_ns();
            book->match(static_cast<uint32_t>(depth * 100), 1000 + static_cast<uint32_t>(lvl));
            mat.record(now_ns() - t0);
        }

        // Cancel remaining
        for (auto* o : orders) {
            if (o->quantity == 0) continue;  // already matched
            uint64_t t0 = now_ns();
            book->cancel(o);
            can.record(now_ns() - t0);
        }

        auto ri = ins.compute();
        auto rm = mat.compute();
        std::cout << "\n  depth=" << std::setw(7) << depth
                  << "  levels=" << N_LEVELS << "\n";
        std::cout << "  Insert p50=" << std::fixed << std::setprecision(1)
                  << ri.p50_ns << "ns  p99=" << ri.p99_ns << "ns\n";
        std::cout << "  Match  p50=" << rm.p50_ns << "ns  p99=" << rm.p99_ns
                  << "ns  p99.9=" << rm.p999_ns << "ns\n";
        (void)can;
    }
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Depth Scaling Benchmark   ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";

    bench_price_level_scaling();
    bench_order_depth_scaling();

    return 0;
}
