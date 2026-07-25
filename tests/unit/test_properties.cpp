#include <hft/utils/config.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/utils/validator.hpp>
#include <random>
#include <iostream>
#include <chrono>
#include <vector>
#include <cassert>
#include <unordered_map>

using namespace std;
using namespace hft::core;

struct PropertyState {
    uint64_t total_inserted_qty = 0;
    uint64_t total_canceled_qty = 0;
    uint64_t total_executed_qty = 0;
    
    // Track active orders to randomly cancel them
    vector<Order*> active_orders;
    unordered_map<uint64_t, Order*> order_map;
    
    SlabAllocator<Order, 10'000'000> allocator;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::BUY> bids;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::SELL> asks;
};

template<Side S>
void execute_match_impl(PropertyState& state, Order* incoming, OrderBookSide<ProductionTraits::MaxPriceLevels, S>& opp_book) {
    while (incoming->quantity > 0) {
        uint32_t best_px = opp_book.get_best_price();
        PriceLevel& level = opp_book.get_level(best_px);
        
        if (level.head == nullptr) break; // No liquidity
        
        // Price condition
        if (incoming->side == Side::BUY && incoming->price_index < best_px) break;
        if (incoming->side == Side::SELL && incoming->price_index > best_px) break;
        
        Order* resting = level.head;
        uint32_t match_qty = min(incoming->quantity, resting->quantity);
        
        incoming->quantity -= match_qty;
        resting->quantity -= match_qty;
        opp_book.reduce_level_volume(best_px, match_qty); // Fix invariant
        
        state.total_executed_qty += (match_qty * 2); // Executed for both parties
        
        if (resting->quantity == 0) {
            opp_book.cancel(resting);
            state.order_map.erase(resting->order_id);
            // We don't free memory in Arena for this basic simulation
        }
    }
}

void execute_match(PropertyState& state, Order* incoming) {
    if (incoming->side == Side::BUY) {
        execute_match_impl(state, incoming, state.asks);
    } else {
        execute_match_impl(state, incoming, state.bids);
    }
}

void validate_invariants(PropertyState& state) {
    // 1. No Crossed Book
    uint32_t best_bid = state.bids.get_best_price();
    uint32_t best_ask = state.asks.get_best_price();
    
    if (state.bids.get_level(best_bid).head != nullptr && state.asks.get_level(best_ask).head != nullptr) {
        if (best_bid >= best_ask) {
            cout << "[FATAL] Invariant Violated: Crossed Book! Bid: " << best_bid << " Ask: " << best_ask << "\n";
            exit(1);
        }
    }
    
    // 2. Quantity Conservation
    uint64_t resting_bids = 0;
    for (uint32_t i = 0; i <= best_bid; i++) resting_bids += state.bids.get_level_stats(i).total_volume;
    
    uint64_t resting_asks = 0;
    for (uint32_t i = best_ask; i < ProductionTraits::MaxPriceLevels; i++) resting_asks += state.asks.get_level_stats(i).total_volume;
    
    uint64_t total_resting = resting_bids + resting_asks;
    uint64_t expected_total = state.total_inserted_qty - state.total_canceled_qty - state.total_executed_qty;
    
    // Inserted quantity represents 1 side. Execution consumes 2 sides.
    // It's easier to just track absolute active quantity
    if (total_resting != expected_total) {
        cout << "[FATAL] Invariant Violated: Quantity Conservation Mismatch!\n";
        cout << "  Resting (Actual):   " << total_resting << "\n";
        cout << "  Resting (Expected): " << expected_total << "\n";
        cout << "  Diff:               " << (long long)total_resting - (long long)expected_total << "\n";
        exit(1);
    }
}

int main(int argc, char** argv) {
    cout << "[Framework] Deterministic Property-Based Tester\n";
    
    uint64_t seed = 42; // Default deterministic seed
    if (argc > 1) {
        seed = stoull(argv[1]);
    }
    cout << "  Using Seed: " << seed << "\n";
    
    mt19937_64 rng(seed);
    uniform_int_distribution<int> action_dist(1, 100);
    uniform_int_distribution<uint32_t> price_dist(100, 200);
    uniform_int_distribution<uint32_t> qty_dist(1, 1000);
    uniform_int_distribution<int> side_dist(0, 1);
    
    PropertyState state;
    OrderValidator<ProductionTraits> validator;
    
    constexpr size_t NUM_OPERATIONS = 5'000'000;
    
    auto start = chrono::high_resolution_clock::now();
    uint64_t next_order_id = 1;
    
    for (size_t i = 0; i < NUM_OPERATIONS; ++i) {
        int action = action_dist(rng);
        
        if (action <= 70 || state.active_orders.empty()) { // 70% Insert
            uint32_t price = price_dist(rng);
            uint32_t qty = qty_dist(rng);
            Side side = side_dist(rng) == 0 ? Side::BUY : Side::SELL;
            
            Order* o = state.allocator.allocate();
            o->order_id = next_order_id++;
            o->client_id = 0;
            o->price_index = price;
            o->quantity = qty;
            o->side = side;
            
            // Validate
            if (validator.validate_qty_price(qty, price)) {
                state.total_inserted_qty += qty;
                
                // Match first
                execute_match(state, o);
                
                // Rest if remaining
                if (o->quantity > 0) {
                    if (side == Side::BUY) state.bids.insert(o);
                    else state.asks.insert(o);
                    
                    state.active_orders.push_back(o);
                    state.order_map[o->order_id] = o;
                }
            }
        } else { // 30% Cancel
            uniform_int_distribution<size_t> idx_dist(0, state.active_orders.size() - 1);
            size_t idx = idx_dist(rng);
            Order* o = state.active_orders[idx];
            
            if (state.order_map.count(o->order_id)) { // Still active
                if (o->side == Side::BUY) state.bids.cancel(o);
                else state.asks.cancel(o);
                
                state.total_canceled_qty += o->quantity;
                state.order_map.erase(o->order_id);
            }
            // Remove from active_orders in O(1)
            state.active_orders[idx] = state.active_orders.back();
            state.active_orders.pop_back();
        }
        
        // Validate Invariants EVERY SINGLE OPERATION
        validate_invariants(state);
    }
    
    auto end = chrono::high_resolution_clock::now();
    double duration = chrono::duration<double, milli>(end - start).count();
    
    cout << "\n[Report]\n";
    cout << "  Operations Generated: " << NUM_OPERATIONS << "\n";
    cout << "  Total Inserted Qty:   " << state.total_inserted_qty << "\n";
    cout << "  Total Canceled Qty:   " << state.total_canceled_qty << "\n";
    cout << "  Total Executed Qty:   " << state.total_executed_qty / 2 << "\n";
    cout << "  Execution Time:       " << duration << " ms\n";
    cout << "  Overhead/Op:          " << (duration * 1000000.0) / NUM_OPERATIONS << " ns\n";
    cout << "  Verdict: ALL INVARIANTS HELD.\n";

    return 0;
}
