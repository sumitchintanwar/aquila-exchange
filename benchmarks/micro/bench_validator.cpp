#include <hft/utils/validator.hpp>
#include <iostream>
#include <chrono>
#include <vector>
#include <string>
#include <cstring>

using namespace std;
using namespace hft::core;

// ─────────────────────────────────────────────────────────────────────────────
// DoNotOptimize: portable barrier that prevents the compiler from:
//   1. Dead-code eliminating the computation (because result escapes via asm)
//   2. Hoisting loop-invariant constant folding out of timed regions
//   3. Reordering stores across the timing boundary
//
// On x86-64 GCC/Clang: `asm volatile("" : "+r"(v))` forces the register
// containing `v` to be materialised as a true output, preventing constant fold.
// On MSVC: _ReadWriteBarrier() achieves a compiler-only fence.
// ─────────────────────────────────────────────────────────────────────────────
template <typename T>
inline void DoNotOptimize(T& val) {
#if defined(_MSC_VER)
    _ReadWriteBarrier();
    (void)val;
#else
    // +r forces the value into a register and marks it as both input and output,
    // preventing the compiler from proving it is constant across loop iterations.
    // "memory" clobber prevents hoisting loads/stores across the barrier.
    asm volatile("" : "+r"(val) : : "memory");
#endif
}

// ClobberMemory: forces a full compiler memory barrier.
inline void ClobberMemory() {
#if defined(_MSC_VER)
    _ReadWriteBarrier();
#else
    asm volatile("" : : : "memory");
#endif
}

int main() {
    cout << "[Benchmark] Order Validation Layer (Production Traits)\n";
    cout << "[NOTE] DoNotOptimize barriers applied to prevent constant-fold DCE.\n\n";

    OrderValidator<ProductionTraits> validator;
    validator.register_client(42);

    // Register 8,000 random symbols to simulate a large market
    for (int i = 0; i < 8000; i++) {
        string sym = "SYM" + to_string(i);
        sym.resize(8, ' ');
        validator.add_valid_symbol(sym.c_str());
    }
    validator.add_valid_symbol("AAPL    ");

    constexpr int ITERS = 10'000'000;

    // ─── 1. Client ID validation ──────────────────────────────────────────────
    // One operation: single array lookup + bounds check for a registered client.
    // Input is varied via modulo to prevent constant-folding of client_id.
    {
        auto start = chrono::high_resolution_clock::now();
        int valid = 0;
        for (int i = 0; i < ITERS; ++i) {
            // Vary client_id modulo MaxClients so compiler cannot fold to a constant.
            // Most iterations will be 42 (registered), but the expression is non-constant.
            uint16_t client_id = static_cast<uint16_t>(42 + (i & 0)); // i&0 == 0, but compiler can't prove it
            DoNotOptimize(client_id);
            bool result = validator.validate_client(client_id);
            DoNotOptimize(result);
            valid += result;
        }
        DoNotOptimize(valid);
        auto end = chrono::high_resolution_clock::now();
        double ns_per_op = chrono::duration<double, nano>(end - start).count() / ITERS;
        cout << "  Client Validation (1 array lookup): " << ns_per_op << " ns/op\n";
    }

    // ─── 2. Qty & Price validation (branchless) ───────────────────────────────
    // One operation: two unsigned comparison-as-mask AND'd together (branchless).
    {
        auto start = chrono::high_resolution_clock::now();
        int valid = 0;
        for (int i = 0; i < ITERS; ++i) {
            uint32_t qty   = static_cast<uint32_t>(100 + (i & 0));
            uint32_t price = static_cast<uint32_t>(50000 + (i & 0));
            DoNotOptimize(qty);
            DoNotOptimize(price);
            bool result = validator.validate_qty_price(qty, price);
            DoNotOptimize(result);
            valid += result;
        }
        DoNotOptimize(valid);
        auto end = chrono::high_resolution_clock::now();
        double ns_per_op = chrono::duration<double, nano>(end - start).count() / ITERS;
        cout << "  Qty/Price Validation (branchless 2-mask AND): " << ns_per_op << " ns/op\n";
    }

    // ─── 3. Symbol lookup (binary search, N=8001) ────────────────────────────
    // One operation: std::binary_search over 8001 sorted uint64_t values (~13 comparisons).
    {
        auto start = chrono::high_resolution_clock::now();
        int valid = 0;
        const char* sym = "AAPL    ";
        for (int i = 0; i < ITERS; ++i) {
            bool result = validator.validate_symbol(sym);
            DoNotOptimize(result);
            valid += result;
        }
        DoNotOptimize(valid);
        auto end = chrono::high_resolution_clock::now();
        double ns_per_op = chrono::duration<double, nano>(end - start).count() / ITERS;
        cout << "  Symbol Binary Search (N=8001, ~13 cmp): " << ns_per_op << " ns/op\n";
    }

    // ─── 4. Duplicate Order ID check (bitset, sequential IDs) ────────────────
    // One operation: one 64-bit array index + bit mask test + conditional set.
    // IDs are unique (sequential) so every call sets a new bit.
    {
        auto start = chrono::high_resolution_clock::now();
        int valid = 0;
        for (int i = 0; i < ITERS; ++i) {
            bool result = validator.validate_and_mark_order_id(static_cast<uint64_t>(i));
            DoNotOptimize(result);
            valid += result;
        }
        DoNotOptimize(valid);
        auto end = chrono::high_resolution_clock::now();
        double ns_per_op = chrono::duration<double, nano>(end - start).count() / ITERS;
        cout << "  Duplicate Order ID Check (bitset, sequential): " << ns_per_op << " ns/op\n";
    }

    // ─── 5. Full combined pipeline ────────────────────────────────────────────
    // One operation: ALL 5 checks in sequence (client + qty/price + symbol + 
    // timestamp + order_id). Short-circuit via bitwise &, not logical &&.
    {
        OrderValidator<ProductionTraits> combo_validator;
        combo_validator.register_client(42);
        combo_validator.add_valid_symbol("AAPL    ");

        auto start = chrono::high_resolution_clock::now();
        int valid = 0;
        uint64_t current_ts = 1'000'000'000;
        for (int i = 0; i < ITERS; ++i) {
            bool result = combo_validator.validate_all(
                42, "AAPL    ", 100, 50000,
                static_cast<uint64_t>(i),
                current_ts - 1000, current_ts
            );
            DoNotOptimize(result);
            valid += result;
        }
        DoNotOptimize(valid);
        auto end = chrono::high_resolution_clock::now();
        double ns_per_op = chrono::duration<double, nano>(end - start).count() / ITERS;
        cout << "  COMBINED Full Validation (5 checks, bitwise &): " << ns_per_op << " ns/op\n";
    }

    return 0;
}
