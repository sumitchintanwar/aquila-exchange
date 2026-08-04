// benchmarks/system/bench_e2e_pipeline.cpp
//
// Level 2 — End-to-End Pipeline Latency Benchmark
//
// Measures wire-to-wire latency of the full order processing pipeline:
//   OUCH parse → Risk validation → Order book insert → ITCH serialize
//
// Reports:
//   - Full tail statistics (min/max/mean/stddev/variance/p50–p99.99) for each stage
//   - Unpolluted wire-to-wire in-memory latency (zero intermediate timer overhead)
//   - Peak single-core burst throughput across workload sizes (1K to 5M orders)

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/protocol/ouch_format.hpp>
#include <hft/protocol/itch_format.hpp>
#include <hft/risk/risk_gateway.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/net/spsc_queue.hpp>

#include <array>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <vector>

using namespace hft::core;
using namespace hft::core::risk;
using namespace hft::core::ouch;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Pipeline Stages
// ─────────────────────────────────────────────────────────────────────────────

// Simulate OUCH binary parse (extract order fields from a raw packet).
inline void stage_ouch_parse(const EnterOrder* raw, uint32_t& out_price,
                              uint32_t& out_qty, char& out_side) noexcept {
    out_price = get_price(raw);
    out_qty   = get_shares(raw);
    out_side  = raw->side;
}

// Simulate ITCH serialize (build a 40-byte market-data message).
inline void stage_itch_serialize(uint8_t* buf, uint64_t gsn,
                                  uint32_t price, uint32_t qty) noexcept {
    buf[0] = 'A';                          // message type
    std::memcpy(buf + 1,  &gsn,   8);
    std::memcpy(buf + 9,  &price, 4);
    std::memcpy(buf + 13, &qty,   4);
}

// ─────────────────────────────────────────────────────────────────────────────
// Per-Stage and Wire-to-Wire Latency Benchmark
// ─────────────────────────────────────────────────────────────────────────────

static void benchmark_stage_latency(size_t n_orders) {
    std::cout << "\n=== Component Stage Latency & Wire-to-Wire Latency (N=" << n_orders << ") ===\n";

    // Pre-trade risk gateway
    PreTradeRiskGateway gateway;
    RiskProfile& profile = gateway.get_profile(1);
    profile.max_shares_per_order   = 1'000'000;
    profile.max_notional_per_order = 1'000'000'000;
    profile.max_net_long_position  = 1'000'000'000;
    profile.max_net_short_position = 1'000'000'000;
    gateway.get_profile_cold(1).authorized_symbols[42] = true;
    gateway.get_rate_limiter(1).configure(10'000'000, 1'000'000, 1'000'000);
    gateway.update_ltp(42, 500'000);

    // Build OUCH packets
    std::vector<EnterOrder> packets(n_orders);
    for (size_t i = 0; i < n_orders; ++i) {
        EnterOrder& p = packets[i];
        std::memset(&p, 0, sizeof(p));
        set_price(&p, 500'000);
        set_shares(&p, 100);
        p.side = 'B';
        std::snprintf(reinterpret_cast<char*>(p.token), 14,
                      "TOK%010zu", i);
    }

    uint8_t itch_buf[40]{};
    uint64_t gsn = 1;

    // ── PASS A: Unpolluted Wire-to-Wire Latency (Zero intermediate timer calls) ──
    LatencyStats stat_e2e(n_orders);
    auto slab_a = std::make_unique<SlabAllocator<Order, 600'000>>();
    auto bids_a = std::make_unique<OrderBookSide<100'000, Side::BUY>>();

    for (size_t i = 0; i < n_orders; ++i) {
        uint64_t t0 = now_ns();

        // 1. OUCH parse
        uint32_t price, qty; char side;
        stage_ouch_parse(&packets[i], price, qty, side);
        do_not_optimize(price);
        do_not_optimize(qty);
        do_not_optimize(side);

        // 2. Risk validation
        char risk_result = gateway.validate_order(1, &packets[i], 42, gsn);
        do_not_optimize(risk_result);

        // 3. Order book insert
        Order* o = slab_a->allocate();
        o->order_id = i;
        o->client_id = 1;
        o->price_index = 5000 + (i % 256);
        o->quantity = 100;
        o->side = Side::BUY;
        bids_a->insert(o);
        do_not_optimize(o);

        // 4. ITCH serialize
        stage_itch_serialize(itch_buf, gsn++, price, qty);
        do_not_optimize(itch_buf);

        uint64_t t1 = now_ns();
        stat_e2e.record(t1 - t0);
    }

    // ── PASS B: Isolated Component Micro-Latencies ──
    LatencyStats stat_parse(n_orders), stat_risk(n_orders), stat_book(n_orders), stat_itch(n_orders);
    auto slab_b = std::make_unique<SlabAllocator<Order, 600'000>>();
    auto bids_b = std::make_unique<OrderBookSide<100'000, Side::BUY>>();

    for (size_t i = 0; i < n_orders; ++i) {
        uint32_t price = 0, qty = 0; char side = 0;

        // Stage 1
        uint64_t t0 = now_ns();
        stage_ouch_parse(&packets[i], price, qty, side);
        do_not_optimize(price);
        uint64_t t1 = now_ns();
        stat_parse.record(t1 - t0);

        // Stage 2
        uint64_t t2 = now_ns();
        char risk_result = gateway.validate_order(1, &packets[i], 42, gsn);
        do_not_optimize(risk_result);
        uint64_t t3 = now_ns();
        stat_risk.record(t3 - t2);

        // Stage 3
        Order* o = slab_b->allocate();
        o->order_id = i;
        o->client_id = 1;
        o->price_index = 5000 + (i % 256);
        o->quantity = 100;
        o->side = Side::BUY;
        uint64_t t4 = now_ns();
        bids_b->insert(o);
        do_not_optimize(o);
        uint64_t t5 = now_ns();
        stat_book.record(t5 - t4);

        // Stage 4
        uint64_t t6 = now_ns();
        stage_itch_serialize(itch_buf, gsn++, price, qty);
        do_not_optimize(itch_buf);
        uint64_t t7 = now_ns();
        stat_itch.record(t7 - t6);
    }

    stat_parse.print_report("Stage 1: OUCH Parse");
    stat_risk.print_report("Stage 2: Pre-Trade Risk");
    stat_book.print_report("Stage 3: Order Book Insert");
    stat_itch.print_report("Stage 4: ITCH Serialize");
    stat_e2e.print_report("Wire-to-Wire In-Memory Pipeline (No Network I/O)");
}

// ─────────────────────────────────────────────────────────────────────────────
// Burst Throughput Scaling
// ─────────────────────────────────────────────────────────────────────────────

static void benchmark_throughput_scaling() {
    std::cout << "\n=== Single-Core Burst Throughput Capacity ===\n";
    std::cout << "  Unpaced back-to-back in-memory order processing.\n";
    std::cout << std::left
              << std::setw(22) << "Workload (Orders)"
              << std::setw(24) << "Burst Tput (ops/sec)"
              << std::setw(16) << "p50 (ns)"
              << std::setw(16) << "p99 (ns)"
              << std::setw(16) << "p99.9 (ns)"
              << "Status\n";
    std::cout << std::string(98, '-') << "\n";

    PreTradeRiskGateway gateway;
    RiskProfile& profile = gateway.get_profile(1);
    profile.max_shares_per_order   = 1'000'000;
    profile.max_notional_per_order = 1'000'000'000;
    profile.max_net_long_position  = 1'000'000'000;
    profile.max_net_short_position = 1'000'000'000;
    gateway.get_profile_cold(1).authorized_symbols[42] = true;
    gateway.get_rate_limiter(1).configure(100'000'000, 100'000'000, 100'000'000);
    gateway.update_ltp(42, 500'000);

    constexpr size_t TIERS[] = {
        1'000, 10'000, 100'000, 1'000'000, 5'000'000
    };

    double prev_measured = 0.0;
    bool saturated = false;

    for (size_t target : TIERS) {
        size_t n = target;
        LatencyStats stats(n);

        // Pre-build packets
        std::vector<EnterOrder> packets(n);
        for (size_t i = 0; i < n; ++i) {
            std::memset(&packets[i], 0, sizeof(EnterOrder));
            set_price(&packets[i], 500'000);
            set_shares(&packets[i], 100);
            packets[i].side = 'B';
            std::snprintf(reinterpret_cast<char*>(packets[i].token), 14,
                          "T%012zu", i);
        }

        uint8_t itch_buf[40]{};
        uint64_t gsn = 1;

        auto slab = std::make_unique<SlabAllocator<Order, 5'100'000>>();
        auto bids = std::make_unique<OrderBookSide<100'000, Side::BUY>>();

        uint64_t run_start = now_ns();
        for (size_t i = 0; i < n; ++i) {
            uint64_t t0 = now_ns();
            uint32_t price = get_price(&packets[i]);
            uint32_t qty   = get_shares(&packets[i]);
            char risk_res = gateway.validate_order(1, &packets[i], 42, gsn);
            (void)risk_res;
            Order* o = slab->allocate();
            o->order_id = i;
            o->client_id = 1;
            o->price_index = 5000 + (i % 256);
            o->quantity = 100;
            o->side = Side::BUY;
            bids->insert(o);
            stage_itch_serialize(itch_buf, gsn++, price, qty);
            stats.record(now_ns() - t0);
        }
        uint64_t run_end = now_ns();

        double elapsed_s   = static_cast<double>(run_end - run_start) / 1e9;
        double measured_ops = static_cast<double>(n) / elapsed_s;

        auto rpt = stats.compute();
        bool sat = (!saturated && prev_measured > 0.0 &&
                    measured_ops < prev_measured * 0.85);
        if (sat) saturated = true;

        std::cout << std::fixed << std::setprecision(0)
                  << std::setw(22) << target
                  << std::setw(24) << static_cast<uint64_t>(measured_ops)
                  << std::setprecision(1)
                  << std::setw(16) << rpt.p50_ns
                  << std::setw(16) << rpt.p99_ns
                  << std::setw(16) << rpt.p999_ns
                  << (sat ? "⚠ SATURATION" : "OK") << "\n";

        prev_measured = measured_ops;
    }
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 E2E Pipeline Benchmark   ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";

    benchmark_stage_latency(500'000);
    benchmark_throughput_scaling();

    return 0;
}
