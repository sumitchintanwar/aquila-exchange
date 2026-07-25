#include <hft/utils/allocator.hpp>
#include <hft/net/spsc_queue.hpp>
#include <hft/matcher/order_book.hpp>
#include <iostream>
#include <cassert>

using namespace std;

using namespace hft::core;

void test_allocator() {
    cout << "Testing ArenaAllocator...\n";
    ArenaAllocator<1024 * 1024> arena;
    void* ptr1 = arena.allocate(128, 64);
    void* ptr2 = arena.allocate(256, 64);
    assert(ptr1 != nullptr);
    assert(ptr2 != nullptr);
    assert(reinterpret_cast<size_t>(ptr1) % 64 == 0);
    assert(reinterpret_cast<size_t>(ptr2) % 64 == 0);
    
    cout << "Testing SlabAllocator...\n";
    SlabAllocator<Order, 1000> slab;
    Order* o1 = slab.allocate();
    assert(o1 != nullptr);
    slab.deallocate(o1);
    
    slab.compact(); // Test compaction
}

void test_spsc() {
    cout << "Testing SPSCRingBuffer...\n";
    SPSCRingBuffer<int, 1024> queue;
    assert(queue.push(42));
    int val = 0;
    assert(queue.pop(val));
    assert(val == 42);
}

void test_order_book() {
    cout << "Testing OrderBook...\n";
    SlabAllocator<Order, 1000> slab;
    OrderBookSide<10000, Side::BUY> bids;
    
    Order* o1 = slab.allocate();
    o1->order_id = 1;
    o1->price_index = 100;
    o1->quantity = 50;
    o1->side = Side::BUY;
    
    Order* o2 = slab.allocate();
    o2->order_id = 2;
    o2->price_index = 100;
    o2->quantity = 100;
    o2->side = Side::BUY;
    
    Order* o3 = slab.allocate();
    o3->order_id = 3;
    o3->price_index = 105;
    o3->quantity = 25;
    o3->side = Side::BUY;
    
    bids.insert(o1);
    bids.insert(o2);
    bids.insert(o3);
    
    assert(bids.get_best_price() == 105);
    assert(bids.get_best_level_stats().total_volume == 25);
    
    bids.cancel(o3);
    assert(bids.get_best_price() == 100);
    assert(bids.get_best_level_stats().total_volume == 150);
}

int main() {
    test_allocator();
    test_spsc();
    test_order_book();
    cout << "All tests passed successfully.\n";
    return 0;
}
