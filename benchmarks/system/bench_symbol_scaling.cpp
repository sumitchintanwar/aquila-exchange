// benchmarks/system/bench_symbol_scaling.cpp
//
// Level 2 — Symbol Scaling Benchmark
//
// Measures how order-book latency and throughput scale with the number of
// distinct trading symbols active simultaneously.
//
// Symbol counts tested: 1, 10, 100, 1 000, 10 000
//
// For each symbol count:
//   - Creates one OrderBookSide per symbol.
//   - Distributes N_ORDERS evenly across all symbols.
//   - Reports full tail statistics (p50–p99.99, stddev, variance).
//   - Reports aggregate throughput (ops/sec).

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

#include <chrono>
#include <iomanip>
#include <iostream>
#include <memory>
#include <vector>

using namespace hft::core;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// Constants
// ─────────────────────────────────────────────────────────────────────────────

constexpr size_t N_ORDERS   = 1'000'000;   // total inserts per symbol-count tier
constexpr size_t MAX_TICKS  = 100'000;
constexpr size_t POOL_CAP   = 1'100'000;   // slab pool large enough for all tiers

// ─────────────────────────────────────────────────────────────────────────────
// Single-symbol book alias
// ─────────────────────────────────────────────────────────────────────────────

using Book = OrderBookSide<MAX_TICKS, Side::BUY>;

// ─────────────────────────────────────────────────────────────────────────────
// Run benchmark for a given symbol count
// ─────────────────────────────────────────────────────────────────────────────

static void run_symbol_count(size_t n_symbols) {
    // Allocate books on the heap — one per symbol
    std::vector<std::unique_ptr<Book>> books;
    books.reserve(n_symbols);
    for (size_t i = 0; i < n_symbols; ++i) {
        books.push_back(std::make_unique<Book>());
    }

    // Single shared slab allocator
    // N_ORDERS orders spread across all symbols
    const size_t per_symbol = N_ORDERS / n_symbols;
    const size_t actual_n   = per_symbol * n_symbols;

    // Pre-allocate all orders
    std::vector<Order*> orders;
    orders.reserve(actual_n);

    auto slab = std::make_unique<SlabAllocator<Order, POOL_CAP>>();

    for (size_t sym = 0; sym < n_symbols; ++sym) {
        for (size_t i = 0; i < per_symbol; ++i) {
            Order* o = slab->allocate();
            o->order_id   = sym * per_symbol + i;
            o->client_id  = 1;
            o->price_index = 5000 + (i % 1000);
            o->quantity   = 100;
            o->side       = Side::BUY;
            orders.push_back(o);
        }
    }

    LatencyStats stats(actual_n);

    // Benchmark: insert all orders, cycling through symbols
    for (size_t i = 0; i < actual_n; ++i) {
        size_t sym_idx = i % n_symbols;
        uint64_t t0 = now_ns();
        books[sym_idx]->insert(orders[i]);
        stats.record(now_ns() - t0);
    }

    // Throughput
    auto rpt = stats.compute();
    double tput = static_cast<double>(actual_n) / (rpt.mean_ns * 1e-9 * actual_n);

    std::cout << "\n  symbols=" << std::setw(6) << n_symbols
              << "  N=" << actual_n
              << "  p50=" << std::fixed << std::setprecision(1) << rpt.p50_ns << "ns"
              << "  p99=" << rpt.p99_ns << "ns"
              << "  p99.9=" << rpt.p999_ns << "ns"
              << "  tput=" << std::setprecision(0) << tput / 1e6 << "M ops/s\n";

    stats.print_report("Symbol Scaling: " + std::to_string(n_symbols) + " symbol(s)");
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Symbol Scaling Benchmark  ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";
    std::cout << "  Each tier inserts " << N_ORDERS << " orders distributed across all symbols.\n";

    for (size_t n : {1UL, 10UL, 100UL, 1'000UL, 10'000UL}) {
        run_symbol_count(n);
    }

    return 0;
}
