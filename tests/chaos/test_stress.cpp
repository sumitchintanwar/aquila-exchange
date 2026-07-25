#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/utils/config.hpp>
#include <random>
#include <iostream>
#include <chrono>
#include <vector>
#include <unordered_map>

#ifdef _WIN32
#include <intrin.h>
#else
#include <x86intrin.h>
#endif

using namespace std;
using namespace hft::core;

class StressEngine {
public:
    StressEngine() {}

template<Side S>
    void process_impl(uint64_t id, uint32_t px, uint32_t qty, Side side, OrderBookSide<ProductionTraits::MaxPriceLevels, S>& opp_book) {
        while (qty > 0) {
            uint32_t best_px = opp_book.get_best_price();
            PriceLevel& level = opp_book.get_level(best_px);
            
            if (level.head == nullptr) break;
            if (side == Side::BUY && px < best_px) break;
            if (side == Side::SELL && px > best_px) break;
            
            Order* resting = level.head;
            uint32_t match_qty = min(qty, resting->quantity);
            
            qty -= match_qty;
            resting->quantity -= match_qty;
            opp_book.reduce_level_volume(best_px, match_qty);
            
            if (resting->quantity == 0) {
                opp_book.cancel(resting);
                lookup_.erase(resting->order_id);
                allocator_.deallocate(resting);
            }
        }
        
        if (qty > 0) {
            Order* o = allocator_.allocate();
            if (!o) {
                cout << "[FATAL] Slab Allocator Exhausted!\n";
                exit(1);
            }
            o->order_id = id;
            o->client_id = 0;
            o->price_index = px;
            o->quantity = qty;
            o->side = side;
            
            if (side == Side::BUY) bids_.insert(o);
            else asks_.insert(o);
            lookup_[id] = o;
        }
    }

    void process(uint64_t id, uint32_t px, uint32_t qty, Side side) {
        if (side == Side::BUY) {
            process_impl(id, px, qty, side, asks_);
        } else {
            process_impl(id, px, qty, side, bids_);
        }
    }

    void cancel(uint64_t id) {
        auto it = lookup_.find(id);
        if (it != lookup_.end()) {
            Order* o = it->second;
            if (o->side == Side::BUY) bids_.cancel(o);
            else asks_.cancel(o);
            allocator_.deallocate(o);
            lookup_.erase(it);
        }
    }

    size_t get_active_orders() const {
        return allocator_.get_used();
    }

private:
    SlabAllocator<Order, 10'000'000> allocator_;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::BUY> bids_;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::SELL> asks_;
    std::unordered_map<uint64_t, Order*> lookup_;
};

int main() {
    cout << "[Framework] HFT Stress Testing Suite\n";
    
    StressEngine engine;
    mt19937_64 rng(42);
    uniform_int_distribution<int> action_dist(1, 100);
    uniform_int_distribution<uint32_t> price_dist(5000, 5100); // Tighter spread for more matches
    uniform_int_distribution<uint32_t> qty_dist(1, 100);
    uniform_int_distribution<int> side_dist(0, 1);
    
    std::vector<uint64_t> active_ids;
    active_ids.reserve(10'000'000);
    
    uint64_t next_id = 1;
    constexpr size_t NUM_OPS = 10'000'000;
    
    cout << "  Generating 10,000,000 stochastic operations...\n";
    
    // Arrays to hold pre-generated operations so we measure engine speed, not RNG speed
    struct Op {
        bool is_cancel;
        uint64_t id;
        uint32_t px;
        uint32_t qty;
        Side side;
    };
    std::vector<Op> ops;
    ops.reserve(NUM_OPS);
    
    for (size_t i = 0; i < NUM_OPS; ++i) {
        if (action_dist(rng) <= 70 || active_ids.empty()) {
            uint64_t id = next_id++;
            ops.push_back({false, id, price_dist(rng), qty_dist(rng), side_dist(rng) == 0 ? Side::BUY : Side::SELL});
            active_ids.push_back(id);
        } else {
            uniform_int_distribution<size_t> idx_dist(0, active_ids.size() - 1);
            size_t idx = idx_dist(rng);
            uint64_t id = active_ids[idx];
            
            ops.push_back({true, id, 0, 0, Side::BUY});
            
            active_ids[idx] = active_ids.back();
            active_ids.pop_back();
        }
    }
    
    cout << "  Executing benchmark...\n";
    
    auto start_time = chrono::high_resolution_clock::now();
    uint64_t start_cycles = __rdtsc();
    uint64_t total_sojourn_cycles = 0;
    
    for (const auto& op : ops) {
        if (op.is_cancel) {
            engine.cancel(op.id);
        } else {
            uint64_t before_push = __rdtsc();
            engine.process(op.id, op.px, op.qty, op.side);
            total_sojourn_cycles += (__rdtsc() - before_push);
        }
    }
    
    uint64_t end_cycles = __rdtsc();
    auto end_time = chrono::high_resolution_clock::now();
    
    double ms = chrono::duration<double, milli>(end_time - start_time).count();
    double qps = (NUM_OPS / ms) * 1000.0;
    double cycles_per_op = (double)(end_cycles - start_cycles) / NUM_OPS;
    
    cout << "\n[Report]\n";
    cout << "  Total Operations: " << NUM_OPS << "\n";
    cout << "  Execution Time:   " << ms << " ms\n";
    cout << "  Throughput:       " << qps << " ops/sec\n";
    cout << "  Total Cycles/Op:  " << cycles_per_op << " cycles\n";
    cout << "  Avg Sojourn Time: " << (total_sojourn_cycles / NUM_OPS) << " cycles\n";
    
    cout << "\n[Memory Soak Validation]\n";
    cout << "  Draining remaining active orders...\n";
    for (uint64_t id : active_ids) {
        engine.cancel(id);
    }
    
    cout << "  Allocator Used After Drain:   " << engine.get_active_orders() << "\n";
    if (engine.get_active_orders() == 0) {
        cout << "  Verdict: ZERO MEMORY LEAKS DETECTED.\n";
    } else {
        cout << "  [FATAL] Memory Leak! Allocator drift.\n";
        return 1;
    }
    
    return 0;
}
