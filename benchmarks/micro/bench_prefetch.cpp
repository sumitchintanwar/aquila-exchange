#include <benchmark/benchmark.h>
#include <hft/matcher/order_book.hpp>
#include <vector>
#include <random>

using namespace std;

using namespace hft::core;

constexpr size_t MAX_TICKS = 10000;
constexpr size_t RESTING_ORDERS = 1000;

// Set up a massive price level with 1000 resting orders to defeat the hardware prefetcher
static OrderBookSide<MAX_TICKS, Side::BUY> SetupDeepBook(vector<Order>& arena) {
    OrderBookSide<MAX_TICKS, Side::BUY> book;
    
    // We space out the orders in the arena to ensure they do not accidentally 
    // fall on the same cache line, simulating a highly fragmented heap over time.
    for (size_t i = 0; i < RESTING_ORDERS; ++i) {
        arena[i * 4].order_id = i;
        arena[i * 4].client_id = 1;
        arena[i * 4].price_index = 5000; // All resting at the exact same price level
        arena[i * 4].quantity = 10;
        arena[i * 4].side = Side::BUY;
        book.insert(&arena[i * 4]);
    }
    return book;
}

static void BM_OrderBook_Linked_List_Sweep(benchmark::State& state) {
    // Allocate a large sparse array to guarantee cache misses on traversal
    vector<Order> arena(RESTING_ORDERS * 4);
    
    for (auto _ : state) {
        state.PauseTiming();
        OrderBookSide<MAX_TICKS, Side::BUY> bid_book = SetupDeepBook(arena);
        state.ResumeTiming();
        
        // Incoming aggressive Sell order for 10,000 contracts (sweeps all 1,000 resting orders)
        // This triggers the match() loop which contains HFT_PREFETCH
        uint32_t filled = bid_book.match(10000, 4000); 
        
        benchmark::DoNotOptimize(filled);
    }
    
    state.SetItemsProcessed(int64_t(state.iterations()) * int64_t(RESTING_ORDERS));
}
BENCHMARK(BM_OrderBook_Linked_List_Sweep)->Unit(benchmark::kMicrosecond);

BENCHMARK_MAIN();
