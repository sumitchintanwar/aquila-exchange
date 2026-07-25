#include <hft/utils/allocator.hpp>
#include <hft/matcher/order_book.hpp>
#include <iostream>
#include <vector>
#include <chrono>

using namespace std;

using namespace hft::core;

void benchmark_insert_cancel() {
    constexpr size_t NUM_ORDERS = 10'000'000;
    
    // Allocate on heap to avoid 6.4MB stack allocation exceeding Windows 1MB default stack size
    auto slab = make_unique<SlabAllocator<Order, NUM_ORDERS + 100>>();
    auto bids = make_unique<OrderBookSide<100000, Side::BUY>>();

    vector<Order*> preallocated(NUM_ORDERS);
    for (size_t i = 0; i < NUM_ORDERS; ++i) {
        preallocated[i] = slab->allocate();
        preallocated[i]->price_index = (i % 256) + 100; // Mix of prices within L1d cache range
        preallocated[i]->quantity = 100;
        preallocated[i]->side = Side::BUY;
    }

    // Benchmark Inserts
    auto start_insert = chrono::high_resolution_clock::now();
    for (size_t i = 0; i < NUM_ORDERS; ++i) {
        bids->insert(preallocated[i]);
    }
    auto end_insert = chrono::high_resolution_clock::now();
    
    // Benchmark Cancels
    auto start_cancel = chrono::high_resolution_clock::now();
    for (size_t i = 0; i < NUM_ORDERS; ++i) {
        bids->cancel(preallocated[i]);
    }
    auto end_cancel = chrono::high_resolution_clock::now();

    double insert_time = chrono::duration<double, nano>(end_insert - start_insert).count();
    double cancel_time = chrono::duration<double, nano>(end_cancel - start_cancel).count();

    cout << "[Benchmark] " << NUM_ORDERS << " Orders\n";
    cout << "  Insert Average: " << (insert_time / NUM_ORDERS) << " ns/op\n";
    cout << "  Cancel Average: " << (cancel_time / NUM_ORDERS) << " ns/op\n";
}

int main() {
    benchmark_insert_cancel();
    return 0;
}
