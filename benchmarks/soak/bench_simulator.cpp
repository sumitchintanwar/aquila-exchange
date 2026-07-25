#include <iostream>
#include <vector>
#include <chrono>
#include <memory>
#include <hft/simulator/simulator.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>

using namespace std;

using namespace exchange;
using namespace exchange::simulator;
using namespace hft::core;

int main() {
    cout << "[SIMULATOR] Booting Multi-Agent Macroeconomic Engine...\n";
    
    SimulationOrchestrator orchestrator;
    
    // Generate 100,000 ticks. With 8 agents reacting to regimes, this will synthesize ~500,000+ complex orders
    cout << "[SIMULATOR] Generating Market Participant Behaviors...\n";
    orchestrator.generate_payload(100000);
    
    size_t num_orders = orchestrator.payload.size();
    cout << "[SIMULATOR] Synthesized " << num_orders << " Reactive Agent Orders.\n";
    cout << "[SIMULATOR] Injecting payload into Match Engine Core (Flash Crash Stress Test)...\n";

    // Allocate on heap to avoid large stack
    auto slab = make_unique<SlabAllocator<Order, 2000000>>();
    auto book = make_unique<OrderBookSide<200000, Side::BUY>>();
    
    vector<Order*> preallocated(num_orders);
    for (size_t i = 0; i < num_orders; ++i) {
        preallocated[i] = slab->allocate();
        preallocated[i]->order_id = atoll(orchestrator.payload[i].token);
        preallocated[i]->price_index = orchestrator.payload[i].price % 200000;
        preallocated[i]->quantity = orchestrator.payload[i].shares;
        preallocated[i]->side = Side::BUY;
    }

    // Warmup
    for(size_t i = 0; i < 1000; ++i) {
        book->insert(preallocated[i]);
    }

    auto start = chrono::high_resolution_clock::now();

    size_t processed = 0;
    for (size_t i = 1000; i < num_orders; ++i) {
        book->insert(preallocated[i]);
        processed++;
    }

    auto end = chrono::high_resolution_clock::now();
    double elapsed_ns = chrono::duration_cast<chrono::nanoseconds>(end - start).count();
    
    cout << "==========================================\n";
    cout << " FLASH CRASH REGIME BENCHMARK RESULTS     \n";
    cout << "==========================================\n";
    cout << "Total Orders Processed : " << processed << "\n";
    cout << "Average Latency (ns)   : " << (elapsed_ns / processed) << " ns\n";
    cout << "Throughput (M_Ops/sec) : " << (processed / (elapsed_ns / 1e9)) / 1e6 << " M_Ops\n";
    cout << "==========================================\n";

    return 0;
}
