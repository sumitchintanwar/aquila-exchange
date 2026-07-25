#include <hft/net/sharded_router.hpp>
#include <hft/matcher/matching_thread.hpp>
#include <hft/utils/config.hpp>
#include <iostream>
#include <vector>
#include <chrono>

using namespace std;
using namespace hft::core;

int main() {
    cout << "[Benchmark] Symbol Sharding Architecture (Compile-Time Config)\n";

    // Use ProductionTraits defaults
    using Config = ProductionTraits;
    
    constexpr size_t MSGS_PER_SHARD = 5'000'000;

    ShardedRouter<Config> router;
    
    vector<unique_ptr<MatchingThread<Config>>> threads;
    for (size_t i = 0; i < Config::NumShards; ++i) {
        threads.push_back(make_unique<MatchingThread<Config>>(i, router.get_queue(i), i % 4));
        threads.back()->start();
    }

    auto start = chrono::high_resolution_clock::now();

    OrderMsg msg;
    msg.order_id = 0;
    msg.price = 100;
    msg.quantity = 10;
    msg.side = 0;
    msg.is_cancel = 0;

    uint64_t symbols[Config::NumShards];
    for (size_t i = 0; i < Config::NumShards; ++i) {
        symbols[i] = i; 
    }

    for (size_t i = 0; i < MSGS_PER_SHARD * Config::NumShards; ++i) {
        msg.symbol = symbols[i % Config::NumShards];
        msg.order_id = i;
        
        router.route(msg);
    }

    bool all_done = false;
    while (!all_done) {
        all_done = true;
        for (auto& t : threads) {
            if (t->get_processed_count() < MSGS_PER_SHARD) {
                all_done = false;
                break;
            }
        }
    }
    auto end = chrono::high_resolution_clock::now();

    for (auto& t : threads) {
        t->stop();
    }

    double duration = chrono::duration<double, milli>(end - start).count();
    cout << "  Processed " << MSGS_PER_SHARD * Config::NumShards << " messages across " << Config::NumShards << " shards in " << duration << " ms.\n";
    cout << "  -> Passed\n";

    return 0;
}
