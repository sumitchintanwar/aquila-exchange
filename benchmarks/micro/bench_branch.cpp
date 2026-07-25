#include <benchmark/benchmark.h>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <vector>
#include <random>

using namespace std;

using namespace hft::core;

constexpr size_t NUM_ORDERS = 100000;
constexpr size_t MAX_TICKS = 10000;

// Pre-allocate orders to eliminate allocation noise from the benchmark
vector<Order> GenerateRandomOrders() {
    vector<Order> orders(NUM_ORDERS);
    mt19937 gen(42);
    uniform_int_distribution<uint32_t> px_dist(1000, 9000);
    // 50/50 Coin toss to completely break the CPU's BTB predictor
    uniform_int_distribution<uint8_t> side_dist(0, 1); 

    for (size_t i = 0; i < NUM_ORDERS; ++i) {
        orders[i].order_id = i;
        orders[i].client_id = 1;
        orders[i].price_index = px_dist(gen);
        orders[i].quantity = 100;
        orders[i].side = static_cast<Side>(side_dist(gen));
        orders[i].next = nullptr;
        orders[i].prev = nullptr;
    }
    return orders;
}

static void BM_OrderBook_Templated_Insert(benchmark::State& state) {
    auto orders = GenerateRandomOrders();
    OrderBookSide<MAX_TICKS, Side::BUY> bid_book;
    OrderBookSide<MAX_TICKS, Side::SELL> ask_book;

    for (auto _ : state) {
        for (auto& order : orders) {
            // The branching here simulates the routing layer, but inside the book 
            // itself, the insert() logic is now 100% statically compiled and branchless.
            if (order.side == Side::BUY) {
                bid_book.insert(&order);
            } else {
                ask_book.insert(&order);
            }
            benchmark::DoNotOptimize(order);
        }
    }
    
    state.SetItemsProcessed(int64_t(state.iterations()) * int64_t(NUM_ORDERS));
}
BENCHMARK(BM_OrderBook_Templated_Insert)->Unit(benchmark::kMicrosecond);

BENCHMARK_MAIN();
