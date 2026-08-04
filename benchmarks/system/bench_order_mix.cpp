// benchmarks/system/bench_order_mix.cpp
//
// Level 2 — Order Mix Benchmark
//
// Measures latency and throughput for five distinct order workload compositions:
//   1. 100% Limit Orders  (insert resting orders)
//   2. 100% Cancel Orders (cancel resting orders)
//   3. 100% Market Orders (aggressive, sweeps book)
//   4. 50 / 50            (50% limit, 50% cancel)
//   5. Production Mix     (70% limit, 20% cancel, 10% market)
//
// Each mix reports full tail statistics: min/max/mean/stddev/p50–p99.99

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <array>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Helpers
// ─────────────────────────────────────────────────────────────────────────────

constexpr size_t BOOK_DEPTH  = 100'000;  // max ticks
constexpr size_t POOL_SIZE   = 400'000;
constexpr size_t N_ORDERS    = 500'000;  // samples per mix scenario

struct MixScenario {
    const char* name;
    double      pct_limit;   // fraction that are new limit inserts
    double      pct_cancel;  // fraction that are cancels of resting orders
    // remainder are market (aggressive match)
};

static constexpr MixScenario SCENARIOS[] = {
    {"100% Limit",        1.00, 0.00},
    {"100% Cancel",       0.00, 1.00},
    {"100% Market",       0.00, 0.00},
    {"50/50 Limit+Cancel",0.50, 0.50},
    {"Production Mix",    0.70, 0.20},  // 10% market
};

// ─────────────────────────────────────────────────────────────────────────────
// Run one mix scenario
// ─────────────────────────────────────────────────────────────────────────────

static void run_scenario(const MixScenario& s) {
    // Fresh book and allocator for every scenario
    auto slab  = std::make_unique<SlabAllocator<Order, POOL_SIZE>>();
    auto bids  = std::make_unique<OrderBookSide<BOOK_DEPTH, Side::BUY>>();
    auto asks  = std::make_unique<OrderBookSide<BOOK_DEPTH, Side::SELL>>();

    // Pre-seed 100K resting bid orders so cancels and market orders have targets
    constexpr size_t SEED = 100'000;
    std::vector<Order*> resting(SEED, nullptr);
    for (size_t i = 0; i < SEED; ++i) {
        Order* o = slab->allocate();
        o->order_id   = i;
        o->client_id  = 1;
        o->price_index = 5000 + (i % 500);
        o->quantity   = 100;
        o->side       = Side::BUY;
        bids->insert(o);
        resting[i] = o;
    }

    size_t n_limit  = static_cast<size_t>(N_ORDERS * s.pct_limit);
    size_t n_cancel = static_cast<size_t>(N_ORDERS * s.pct_cancel);
    size_t n_market = N_ORDERS - n_limit - n_cancel;

    LatencyStats stats(N_ORDERS);
    size_t resting_idx = 0;

    // --- Limit orders ---
    for (size_t i = 0; i < n_limit; ++i) {
        uint64_t t0 = now_ns();
        Order* o = slab->allocate();
        if (o) {
            o->order_id   = SEED + i;
            o->client_id  = 1;
            o->price_index = 4500 + (i % 500);
            o->quantity   = 100;
            o->side       = Side::BUY;
            bids->insert(o);
        }
        stats.record(now_ns() - t0);
    }

    // --- Cancel orders ---
    for (size_t i = 0; i < n_cancel; ++i) {
        size_t idx = (resting_idx++) % SEED;
        uint64_t t0 = now_ns();
        if (resting[idx]) {
            bids->cancel(resting[idx]);
            slab->deallocate(resting[idx]);
            resting[idx] = nullptr;
        }
        stats.record(now_ns() - t0);
    }

    // --- Market orders (aggressive match against asks) ---
    // Seed the ask side with liquidity for market orders to consume
    for (size_t i = 0; i < n_market && i < SEED; ++i) {
        Order* o = slab->allocate();
        if (o) {
            o->order_id   = 2 * SEED + i;
            o->client_id  = 2;
            o->price_index = 5500 + (i % 500);
            o->quantity   = 200;
            o->side       = Side::SELL;
            asks->insert(o);
        }
    }
    for (size_t i = 0; i < n_market; ++i) {
        uint64_t t0 = now_ns();
        asks->match(100, 6000);  // aggressive buy sweeping asks
        stats.record(now_ns() - t0);
    }

    stats.print_report(std::string("Order Mix: ") + s.name);
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Order Mix Benchmark       ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  N = " << N_ORDERS << " operations per scenario\n";

    for (const auto& s : SCENARIOS) {
        run_scenario(s);
    }

    return 0;
}
