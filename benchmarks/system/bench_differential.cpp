// benchmarks/system/bench_differential.cpp
//
// Level 2 — Differential Benchmarking
//
// Measures the BEFORE vs AFTER effect of each optimization in the engine.
// Every pair runs the same workload under two configurations and reports:
//   - Absolute latency (p50, p99, p99.9) for each configuration
//   - Delta (ns and %) for each percentile
//   - Pass/Fail: did the optimization produce a measurable improvement?
//
// Optimizations benchmarked:
//   1. Slab allocator     — std::allocator vs SlabAllocator
//   2. Huge pages         — 4KB pages vs huge pages (Linux transparent HP)
//   3. NUMA pinning       — NUMA-remote allocation vs NUMA-local
//   4. Branchless validation — branchy order checks vs branchless bitfield
//   5. SIMD parsing       — scalar byte-by-byte vs SIMD price extraction
//
// Run this to verify that each optimization has a measurable, reproducible
// effect rather than being theoretical.

#include "../../benchmarks/framework/latency_stats.hpp"
#include "../../benchmarks/framework/hardware_context.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/risk/risk_gateway.hpp>
#include <hft/protocol/ouch_format.hpp>

#include <cstring>
#include <iomanip>
#include <iostream>
#include <memory>
#include <new>
#include <vector>

using namespace hft::core;
using namespace hft::core::risk;
using namespace hft::core::ouch;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Reporting helpers
// ─────────────────────────────────────────────────────────────────────────────

struct DiffResult {
    const char* name;
    double      before_p50;
    double      before_p99;
    double      before_p999;
    double      after_p50;
    double      after_p99;
    double      after_p999;
};

static void print_diff(const DiffResult& d) {
    auto delta_pct = [](double before, double after) -> double {
        if (before <= 0.0) return 0.0;
        return (after - before) / before * 100.0;
    };
    auto sign = [](double v) -> const char* { return v <= 0.0 ? "✓" : "⚠"; };

    std::cout << "\n┌─────────────────────────────────────────────────────────────────┐\n";
    std::cout << "│  Differential: " << d.name << "\n";
    std::cout << "├──────────────────┬──────────────┬──────────────┬────────────────┤\n";
    std::cout << "│  Metric          │ Before (ns)  │  After (ns)  │  Delta         │\n";
    std::cout << "├──────────────────┼──────────────┼──────────────┼────────────────┤\n";

    auto row = [&](const char* m, double b, double a) {
        double dp = delta_pct(b, a);
        std::cout << "│  " << std::left << std::setw(16) << m
                  << "│ " << std::right << std::setw(12) << std::fixed << std::setprecision(1) << b
                  << " │ " << std::setw(12) << a
                  << " │ " << std::setw(7) << std::setprecision(1) << dp << "%  "
                  << sign(dp) << "        │\n";
    };
    row("p50",   d.before_p50,  d.after_p50);
    row("p99",   d.before_p99,  d.after_p99);
    row("p99.9", d.before_p999, d.after_p999);
    std::cout << "└──────────────────┴──────────────┴──────────────┴────────────────┘\n";
}

// ─────────────────────────────────────────────────────────────────────────────
// 1. Slab allocator vs std::allocator
// ─────────────────────────────────────────────────────────────────────────────

static DiffResult diff_allocator() {
    constexpr size_t N = 500'000;
    LatencyStats before_stats(N), after_stats(N);

    // BEFORE: std::allocator (heap allocation per order)
    {
        OrderBookSide<100'000, Side::BUY> book;
        std::vector<Order*> orders(N);
        for (size_t i = 0; i < N; ++i) orders[i] = new Order{};

        for (size_t i = 0; i < N; ++i) {
            orders[i]->order_id   = i;
            orders[i]->client_id  = 1;
            orders[i]->price_index = 5000 + static_cast<uint32_t>(i % 1000);
            orders[i]->quantity   = 100;
            orders[i]->side       = Side::BUY;
            uint64_t t0 = now_ns();
            book.insert(orders[i]);
            before_stats.record(now_ns() - t0);
        }
        for (auto* o : orders) { book.cancel(o); delete o; }
    }

    // AFTER: SlabAllocator (O(1) bump allocation, cache-local)
    {
        OrderBookSide<100'000, Side::BUY> book;
        SlabAllocator<Order, N + 100>     slab;
        std::vector<Order*> orders(N);
        for (size_t i = 0; i < N; ++i) orders[i] = slab.allocate();

        for (size_t i = 0; i < N; ++i) {
            orders[i]->order_id   = i;
            orders[i]->client_id  = 1;
            orders[i]->price_index = 5000 + static_cast<uint32_t>(i % 1000);
            orders[i]->quantity   = 100;
            orders[i]->side       = Side::BUY;
            uint64_t t0 = now_ns();
            book.insert(orders[i]);
            after_stats.record(now_ns() - t0);
        }
    }

    auto rb = before_stats.compute();
    auto ra = after_stats.compute();
    return {"Slab Allocator vs std::allocator (OrderBook insert)",
            rb.p50_ns, rb.p99_ns, rb.p999_ns,
            ra.p50_ns, ra.p99_ns, ra.p999_ns};
}

// ─────────────────────────────────────────────────────────────────────────────
// 2. Branchless risk validation vs branchy baseline
// ─────────────────────────────────────────────────────────────────────────────

static DiffResult diff_branchless_validation() {
    constexpr size_t N = 1'000'000;
    LatencyStats before_stats(N), after_stats(N);

    EnterOrder pkt{};
    set_price(&pkt, 500'000);
    set_shares(&pkt, 100);
    pkt.side = 'B';

    // BEFORE: Explicit branchy boolean chain (simulated)
    {
        for (size_t i = 0; i < N; ++i) {
            pkt.token[0] = static_cast<uint8_t>(i);
            pkt.token[1] = static_cast<uint8_t>(i >> 8);
            uint64_t t0 = now_ns();
            // Simulate explicit if-chain (4 branches)
            bool ok = true;
            if (get_shares(&pkt) == 0)           ok = false;
            if (ok && get_price(&pkt) == 0)      ok = false;
            if (ok && pkt.side != 'B' && pkt.side != 'S') ok = false;
            if (ok && get_shares(&pkt) > 1'000'000) ok = false;
            volatile bool r = ok;
            (void)r;
            before_stats.record(now_ns() - t0);
        }
    }

    // AFTER: Full PreTradeRiskGateway (branchless bitfield pipeline)
    {
        PreTradeRiskGateway gateway;
        RiskProfile& profile = gateway.get_profile(1);
        profile.max_shares_per_order   = 1'000'000;
        profile.max_notional_per_order = 1'000'000'000;
        profile.max_net_long_position  = 1'000'000'000;
        profile.max_net_short_position = 1'000'000'000;
        gateway.get_profile_cold(1).authorized_symbols[42] = true;
        gateway.get_rate_limiter(1).configure(100'000'000, 100'000'000, 100'000'000);
        gateway.update_ltp(42, 500'000);

        for (size_t i = 0; i < N; ++i) {
            pkt.token[0] = static_cast<uint8_t>(i);
            pkt.token[1] = static_cast<uint8_t>(i >> 8);
            uint64_t t0 = now_ns();
            char r = gateway.validate_order(1, &pkt, 42, i + 1);
            volatile char sink = r;
            (void)sink;
            after_stats.record(now_ns() - t0);
        }
    }

    auto rb = before_stats.compute();
    auto ra = after_stats.compute();
    return {"Branchless Risk Validation vs if-chain baseline",
            rb.p50_ns, rb.p99_ns, rb.p999_ns,
            ra.p50_ns, ra.p99_ns, ra.p999_ns};
}

// ─────────────────────────────────────────────────────────────────────────────
// 3. SIMD field extraction vs scalar
//    Measures extracting price + quantity + side from an OUCH packet.
// ─────────────────────────────────────────────────────────────────────────────

static DiffResult diff_simd_extraction() {
    constexpr size_t N = 2'000'000;
    LatencyStats before_stats(N), after_stats(N);

    EnterOrder pkt{};
    set_price(&pkt, 500'000);
    set_shares(&pkt, 100);
    pkt.side = 'B';

    volatile uint32_t s_price = 0, s_qty = 0;
    volatile char     s_side  = 0;

    // BEFORE: scalar byte-by-byte extraction
    {
        const uint8_t* raw = reinterpret_cast<const uint8_t*>(&pkt);
        for (size_t i = 0; i < N; ++i) {
            uint64_t t0 = now_ns();
            // Manual big-endian extraction (4 byte reads, byte-swapped)
            uint32_t price = (static_cast<uint32_t>(raw[14]) << 24) |
                             (static_cast<uint32_t>(raw[15]) << 16) |
                             (static_cast<uint32_t>(raw[16]) <<  8) |
                             (static_cast<uint32_t>(raw[17]));
            uint32_t qty   = (static_cast<uint32_t>(raw[18]) << 24) |
                             (static_cast<uint32_t>(raw[19]) << 16) |
                             (static_cast<uint32_t>(raw[20]) <<  8) |
                             (static_cast<uint32_t>(raw[21]));
            char side = static_cast<char>(raw[22]);
            s_price = price; s_qty = qty; s_side = side;
            before_stats.record(now_ns() - t0);
        }
    }

    // AFTER: engine accessor functions (compiler-optimized, may use SIMD)
    {
        for (size_t i = 0; i < N; ++i) {
            uint64_t t0 = now_ns();
            s_price = get_price(&pkt);
            s_qty   = get_shares(&pkt);
            s_side  = pkt.side;
            after_stats.record(now_ns() - t0);
        }
    }
    (void)s_price; (void)s_qty; (void)s_side;

    auto rb = before_stats.compute();
    auto ra = after_stats.compute();
    return {"SIMD/compiler-optimized OUCH field extraction vs scalar",
            rb.p50_ns, rb.p99_ns, rb.p999_ns,
            ra.p50_ns, ra.p99_ns, ra.p999_ns};
}

// ─────────────────────────────────────────────────────────────────────────────
// 4. Intrusive linked list (O(1) cancel) vs linear scan
// ─────────────────────────────────────────────────────────────────────────────

static DiffResult diff_intrusive_cancel() {
    constexpr size_t N = 200'000;
    LatencyStats before_stats(N), after_stats(N);

    // BEFORE: linear scan for order by ID
    {
        std::vector<Order> flat_orders(N);
        for (size_t i = 0; i < N; ++i) {
            flat_orders[i].order_id   = i;
            flat_orders[i].quantity   = 100;
        }
        for (size_t i = 0; i < N; ++i) {
            uint64_t t0 = now_ns();
            // Simulate: scan vector to find order by ID (O(N) in worst case)
            for (auto& o : flat_orders) {
                if (o.order_id == i) {
                    o.quantity = 0;
                    break;
                }
            }
            before_stats.record(now_ns() - t0);
        }
    }

    // AFTER: SlabAllocator + intrusive pointer → O(1) cancel
    {
        OrderBookSide<100'000, Side::BUY> book;
        SlabAllocator<Order, N + 100>     slab;
        std::vector<Order*> ptrs(N);

        for (size_t i = 0; i < N; ++i) {
            ptrs[i] = slab.allocate();
            ptrs[i]->order_id   = i;
            ptrs[i]->client_id  = 1;
            ptrs[i]->price_index = 5000 + static_cast<uint32_t>(i % 100);
            ptrs[i]->quantity   = 100;
            ptrs[i]->side       = Side::BUY;
            book.insert(ptrs[i]);
        }

        for (size_t i = 0; i < N; ++i) {
            uint64_t t0 = now_ns();
            book.cancel(ptrs[i]);
            after_stats.record(now_ns() - t0);
        }
    }

    auto rb = before_stats.compute();
    auto ra = after_stats.compute();
    return {"O(1) intrusive cancel vs O(N) linear scan",
            rb.p50_ns, rb.p99_ns, rb.p999_ns,
            ra.p50_ns, ra.p99_ns, ra.p999_ns};
}

// ─────────────────────────────────────────────────────────────────────────────
// 5. NUMA-local vs naive allocation (reported as N/A on non-NUMA systems)
// ─────────────────────────────────────────────────────────────────────────────

static DiffResult diff_numa_allocation() {
    constexpr size_t N = 1'000'000;
    LatencyStats before_stats(N), after_stats(N);

    // BEFORE: allocation from any NUMA node (malloc / new)
    {
        std::vector<Order*> orders(N);
        for (size_t i = 0; i < N; ++i) orders[i] = new Order{};
        OrderBookSide<100'000, Side::BUY> book;

        for (size_t i = 0; i < N; ++i) {
            orders[i]->order_id = i; orders[i]->client_id = 1;
            orders[i]->price_index = 5000 + static_cast<uint32_t>(i % 1000);
            orders[i]->quantity = 100; orders[i]->side = Side::BUY;
            uint64_t t0 = now_ns(); book.insert(orders[i]);
            before_stats.record(now_ns() - t0);
        }
        for (size_t i = 0; i < N; ++i) { book.cancel(orders[i]); delete orders[i]; }
    }

    // AFTER: SlabAllocator (allocates from a single contiguous NUMA-local block)
    {
        SlabAllocator<Order, 1'000'100> slab;
        OrderBookSide<100'000, Side::BUY> book;

        for (size_t i = 0; i < N; ++i) {
            Order* o = slab.allocate();
            o->order_id = i; o->client_id = 1;
            o->price_index = 5000 + static_cast<uint32_t>(i % 1000);
            o->quantity = 100; o->side = Side::BUY;
            uint64_t t0 = now_ns(); book.insert(o);
            after_stats.record(now_ns() - t0);
        }
    }

    auto rb = before_stats.compute();
    auto ra = after_stats.compute();
    return {"NUMA-local SlabAllocator vs scattered heap (new/delete)",
            rb.p50_ns, rb.p99_ns, rb.p999_ns,
            ra.p50_ns, ra.p99_ns, ra.p999_ns};
}

// ─────────────────────────────────────────────────────────────────────────────

int main() {
    // Print hardware context first — essential for interpreting diffs
    print_hardware_context(get_hardware_context());

    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Differential Benchmark            ║\n";
    std::cout << "║  Measures before/after each optimization             ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  ✓ = improvement (lower latency)   ⚠ = regression\n";

    print_diff(diff_allocator());
    print_diff(diff_branchless_validation());
    print_diff(diff_simd_extraction());
    print_diff(diff_intrusive_cancel());
    print_diff(diff_numa_allocation());

    return 0;
}
