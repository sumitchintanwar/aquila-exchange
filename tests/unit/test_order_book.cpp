#include <hft/utils/allocator.hpp>
#include <hft/matcher/order_book.hpp>
#include <iostream>
#include <vector>
#include <cassert>
#include <random>
#include <chrono>

using namespace std;

using namespace hft::core;

void test_unit_insert_cancel() {
    cout << "[Unit Test] Insert & Cancel\n";
    SlabAllocator<Order, 1000> slab;
    OrderBookSide<10000, Side::BUY> bids;

    Order* o1 = slab.allocate();
    o1->order_id = 1; o1->price_index = 100; o1->quantity = 50; o1->side = Side::BUY;
    
    Order* o2 = slab.allocate();
    o2->order_id = 2; o2->price_index = 105; o2->quantity = 10; o2->side = Side::BUY;

    bids.insert(o1);
    bids.insert(o2);

    assert(bids.get_best_price() == 105);
    assert(bids.get_best_level_stats().total_volume == 10);
    assert(bids.get_best_level_stats().order_count == 1);

    bids.cancel(o2);
    
    assert(bids.get_best_price() == 100);
    assert(bids.get_best_level_stats().total_volume == 50);
    assert(bids.get_best_level_stats().order_count == 1);
    
    slab.deallocate(o1);
    slab.deallocate(o2);
    cout << "  -> Passed\n";
}

void test_property_fuzz_volume_invariant() {
    cout << "[Property Test] Volume & Count Invariants over Fuzzed Inputs\n";
    SlabAllocator<Order, 100000> slab;
    OrderBookSide<1000, Side::SELL> asks;

    mt19937 gen(42);
    uniform_int_distribution<uint32_t> price_dist(100, 900);
    uniform_int_distribution<uint32_t> qty_dist(1, 100);

    vector<Order*> active_orders;
    uint64_t expected_total_volume = 0;
    uint32_t expected_total_orders = 0;

    // Fuzz 10,000 inserts
    for (int i = 0; i < 10000; ++i) {
        Order* o = slab.allocate();
        o->order_id = i;
        o->price_index = price_dist(gen);
        o->quantity = qty_dist(gen);
        o->side = Side::SELL;
        
        asks.insert(o);
        active_orders.push_back(o);
        
        expected_total_volume += o->quantity;
        expected_total_orders++;
    }

    // Verify invariants
    uint64_t actual_volume = 0;
    uint32_t actual_orders = 0;
    for (uint32_t px = 0; px < 1000; ++px) {
        actual_volume += asks.get_level_stats(px).total_volume;
        actual_orders += asks.get_level_stats(px).order_count;
    }
    
    assert(actual_volume == expected_total_volume);
    assert(actual_orders == expected_total_orders);

    // Fuzz 5,000 random cancels
    shuffle(active_orders.begin(), active_orders.end(), gen);
    for (int i = 0; i < 5000; ++i) {
        Order* o = active_orders.back();
        active_orders.pop_back();
        
        expected_total_volume -= o->quantity;
        expected_total_orders--;
        
        asks.cancel(o);
        slab.deallocate(o);
    }

    // Verify invariants again
    actual_volume = 0;
    actual_orders = 0;
    for (uint32_t px = 0; px < 1000; ++px) {
        actual_volume += asks.get_level_stats(px).total_volume;
        actual_orders += asks.get_level_stats(px).order_count;
    }
    
    assert(actual_volume == expected_total_volume);
    assert(actual_orders == expected_total_orders);

    // Verify best ask is correct (min price > 0 that has orders)
    uint32_t calculated_best_ask = 999;
    for (uint32_t px = 0; px < 1000; ++px) {
        if (asks.get_level_stats(px).order_count > 0) {
            calculated_best_ask = px;
            break;
        }
    }
    assert(asks.get_best_price() == calculated_best_ask);

    cout << "  -> Passed\n";
}

int main() {
    test_unit_insert_cancel();
    test_property_fuzz_volume_invariant();
    return 0;
}
