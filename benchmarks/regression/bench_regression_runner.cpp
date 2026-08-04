// benchmarks/regression/bench_regression_runner.cpp
//
// Regression History Runner
//
// Runs a fixed set of regression-critical benchmarks and appends results
// to docs/metrics/regression_history.jsonl.
//
// Designed to be run on every commit (e.g. from GitHub Actions or a
// pre-push hook). Results accumulate so performance can be tracked over time.
//
// Benchmarks included:
//   - Order book insert (1M ops)
//   - Order book cancel (1M ops)
//   - Order book match / sweep
//   - Pre-trade risk validation
//   - WAL append (async)
//   - Snapshot save (50K orders)
//   - E2E pipeline (parse → risk → book → ITCH)

#include "bench_regression_store.hpp"
#include "../../benchmarks/framework/latency_stats.hpp"

#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/risk/risk_gateway.hpp>
#include <hft/protocol/ouch_format.hpp>
#include <hft/protocol/itch_format.hpp>
#include <hft/storage/wal_writer.hpp>
#include <hft/utils/snapshot_engine.hpp>

#include <cstring>
#include <filesystem>
#include <iostream>
#include <memory>
#include <vector>

using namespace hft::core;
using namespace hft::core::risk;
using namespace hft::core::ouch;
using namespace hft::bench;
using namespace hft::bench::regression;

// ─────────────────────────────────────────────────────────────────────────────

static void run_orderbook_insert(RegressionStore& store) {
    constexpr size_t N = 1'000'000;
    auto slab = std::make_unique<SlabAllocator<Order, N + 100>>();
    auto bids = std::make_unique<OrderBookSide<100'000, Side::BUY>>();
    std::vector<Order*> orders(N);
    for (size_t i = 0; i < N; ++i) {
        orders[i] = slab->allocate();
        orders[i]->order_id = i; orders[i]->client_id = 1;
        orders[i]->price_index = 5000 + static_cast<uint32_t>(i % 1000);
        orders[i]->quantity = 100; orders[i]->side = Side::BUY;
    }
    LatencyStats stats(N);
    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns(); bids->insert(orders[i]);
        stats.record(now_ns() - t0);
    }
    std::cout << "[regression] orderbook_insert\n";
    store.record("orderbook_insert", stats);
}

static void run_orderbook_cancel(RegressionStore& store) {
    constexpr size_t N = 1'000'000;
    auto slab = std::make_unique<SlabAllocator<Order, N + 100>>();
    auto bids = std::make_unique<OrderBookSide<100'000, Side::BUY>>();
    std::vector<Order*> orders(N);
    for (size_t i = 0; i < N; ++i) {
        orders[i] = slab->allocate();
        orders[i]->order_id = i; orders[i]->client_id = 1;
        orders[i]->price_index = 5000 + static_cast<uint32_t>(i % 1000);
        orders[i]->quantity = 100; orders[i]->side = Side::BUY;
        bids->insert(orders[i]);
    }
    LatencyStats stats(N);
    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns(); bids->cancel(orders[i]);
        stats.record(now_ns() - t0);
    }
    std::cout << "[regression] orderbook_cancel\n";
    store.record("orderbook_cancel", stats);
}

static void run_orderbook_match(RegressionStore& store) {
    constexpr size_t N = 100'000;
    auto slab = std::make_unique<SlabAllocator<Order, N * 10 + 100>>();
    auto bids = std::make_unique<OrderBookSide<100'000, Side::BUY>>();
    for (size_t i = 0; i < N * 10; ++i) {
        Order* o = slab->allocate();
        o->order_id = i; o->client_id = 1;
        o->price_index = 5000 + static_cast<uint32_t>(i % 1000);
        o->quantity = 10'000; o->side = Side::BUY;
        bids->insert(o);
    }
    LatencyStats stats(N);
    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns();
        bids->match(100, 5000 + static_cast<uint32_t>(i % 1000));
        stats.record(now_ns() - t0);
    }
    std::cout << "[regression] orderbook_match\n";
    store.record("orderbook_match", stats);
}

static void run_risk_validation(RegressionStore& store) {
    constexpr size_t N = 1'000'000;
    PreTradeRiskGateway gateway;
    RiskProfile& profile = gateway.get_profile(1);
    profile.max_shares_per_order   = 1'000'000;
    profile.max_notional_per_order = 1'000'000'000;
    profile.max_net_long_position  = 1'000'000'000;
    profile.max_net_short_position = 1'000'000'000;
    gateway.get_profile_cold(1).authorized_symbols[42] = true;
    gateway.get_rate_limiter(1).configure(100'000'000, 100'000'000, 100'000'000);
    gateway.update_ltp(42, 500'000);

    EnterOrder pkt{};
    set_price(&pkt, 500'000); set_shares(&pkt, 100); pkt.side = 'B';

    LatencyStats stats(N);
    for (size_t i = 0; i < N; ++i) {
        pkt.token[0] = static_cast<uint8_t>(i & 0xFF);
        pkt.token[1] = static_cast<uint8_t>((i >> 8) & 0xFF);
        uint64_t t0 = now_ns();
        char r = gateway.validate_order(1, &pkt, 42, i + 1);
        stats.record(now_ns() - t0);
        (void)r;
    }
    std::cout << "[regression] risk_validation\n";
    store.record("risk_validation", stats);
}

static void run_wal_append(RegressionStore& store) {
    constexpr size_t N = 1'000'000;
    const std::string path = "regression_bench.wal";
    std::filesystem::remove(path);
    WalWriter writer(path, FlushPolicy::ASYNC);
    struct alignas(64) P { uint64_t id; char pad[56]; } payload{};

    LatencyStats stats(N);
    for (size_t i = 0; i < N; ++i) {
        payload.id = i;
        uint64_t t0 = now_ns();
        writer.append(i + 1, 0, WalMessageType::NEW_ORDER, &payload, sizeof(payload));
        stats.record(now_ns() - t0);
    }
    std::cout << "[regression] wal_append_async\n";
    store.record("wal_append_async", stats);
    std::filesystem::remove(path);
}

static void run_snapshot_save(RegressionStore& store) {
    constexpr size_t N_ORDERS = 50'000;
    constexpr size_t REPS     = 20;
    const std::string path = "regression_snap.snap";

    OrderBookSide<10'000, Side::BUY> book;
    SlabAllocator<Order, 60'000>     alloc;
    for (uint32_t i = 0; i < N_ORDERS; ++i) {
        Order* o = alloc.allocate();
        o->order_id = i; o->client_id = 1;
        o->price_index = 1000 + (i % 500);
        o->quantity = 100; o->side = Side::BUY;
        book.insert(o);
    }

    LatencyStats stats(REPS);
    for (size_t r = 0; r < REPS; ++r) {
        std::filesystem::remove(path);
        auto logical = book.extract_logical_snapshot();
        uint64_t t0 = now_ns();
        SnapshotEngine::save(path, 1000, 1000, logical);
        stats.record(now_ns() - t0);
    }
    std::cout << "[regression] snapshot_save_50k\n";
    store.record("snapshot_save_50k", stats);
    std::filesystem::remove(path);
}

// ─────────────────────────────────────────────────────────────────────────────

int main() {
    const std::string history_path = "docs/metrics/regression_history.jsonl";

    RegressionStore store(history_path);
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Regression Benchmark Runner       ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  commit: " << store.commit()
              << "  branch: " << store.branch() << "\n";
    std::cout << "  Appending results to: " << history_path << "\n\n";

    run_orderbook_insert(store);
    run_orderbook_cancel(store);
    run_orderbook_match(store);
    run_risk_validation(store);
    run_wal_append(store);
    run_snapshot_save(store);

    std::cout << "\nDone. Results appended to " << history_path << "\n";
    return 0;
}
