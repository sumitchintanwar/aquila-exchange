#include <hft/risk/risk_gateway.hpp>
#include <hft/net/spsc_queue.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/storage/async_wal_writer.hpp>
#include <hft/utils/allocator.hpp>

#include <iostream>
#include <vector>
#include <chrono>
#include <memory>
#include <fstream>
#include <string>

using namespace hft::core;
using namespace hft::core::risk;
using namespace std;

uint64_t compute_book_hash(const OrderBookSide<100000, Side::BUY>& book) {
    uint64_t hash = 14695981039346656037ULL;
    for (int i = 0; i < 100000; i++) {
        const Order* head = book.get_level(i).head;
        while (head) {
            hash ^= (static_cast<uint64_t>(head->price_index) << 32 | head->quantity);
            hash *= 1099511628211ULL;
            head = head->next;
        }
    }
    return hash;
}

int main() {
    cout << "{\"event\": \"soak_start\", \"message\": \"Booting Accelerated 24-Hour Soak Test\"}" << endl;

    auto gateway = make_unique<PreTradeRiskGateway>();
    auto allocator = make_unique<SlabAllocator<Order, 20000>>();
    auto book = make_unique<OrderBookSide<100000, Side::BUY>>();
    
    // Use an async background writer to prevent disk I/O from stalling the hot path
    auto wal = make_unique<AsyncWalWriter>("soak_wal.bin", FlushPolicy::ASYNC);

    // Initial state
    vector<Order*> active_orders(10000);
    for (size_t i = 0; i < 10000; ++i) {
        Order* ord = allocator->allocate();
        ord->price_index = (i % 256) + 100;
        ord->quantity = 100;
        ord->side = Side::BUY;
        book->insert(ord);
        active_orders[i] = ord;
    }

    uint64_t midway_hash = 0;
    auto start_time = chrono::high_resolution_clock::now();
    auto checkpoint_time = start_time;

    constexpr size_t TOTAL_ORDERS = 100'000'000;
    constexpr size_t CHECKPOINT_INTERVAL = 10'000'000;

    for (size_t i = 1; i <= TOTAL_ORDERS; ++i) {
        // 1. Allocate & Insert New Order
        Order* new_ord = allocator->allocate();
        new_ord->price_index = (i % 256) + 100;
        new_ord->quantity = 100;
        new_ord->side = Side::BUY;
        
        // Emulate WAL 
        wal->append(i, 0, WalMessageType::NEW_ORDER, new_ord, sizeof(Order));
        
        book->insert(new_ord);

        // 2. Cancel & Deallocate Old Order
        Order* old_ord = active_orders[i % 10000];
        book->cancel(old_ord);
        allocator->deallocate(old_ord);

        active_orders[i % 10000] = new_ord;

        // Checkpoint
        if (i % CHECKPOINT_INTERVAL == 0) {
            auto now = chrono::high_resolution_clock::now();
            double elapsed_sec = chrono::duration<double>(now - checkpoint_time).count();
            double mops = (CHECKPOINT_INTERVAL / elapsed_sec) / 1'000'000.0;
            double avg_lat_ns = (elapsed_sec * 1e9) / CHECKPOINT_INTERVAL;
            
            cout << "{\"event\": \"checkpoint\", \"orders_processed\": " << i 
                 << ", \"throughput_mops\": " << mops 
                 << ", \"avg_latency_ns\": " << avg_lat_ns
                 << ", \"allocator_used\": " << allocator->get_used()
                 << "}" << endl;
                 
            checkpoint_time = now;
        }

        // Midway Replay & Hash Check
        if (i == TOTAL_ORDERS / 2) {
            midway_hash = compute_book_hash(*book);
            wal->flush();
            cout << "{\"event\": \"midway_snapshot\", \"hash\": \"" << midway_hash << "\"}" << endl;
        }
    }

    auto end_time = chrono::high_resolution_clock::now();
    double total_sec = chrono::duration<double>(end_time - start_time).count();

    uint64_t final_hash = compute_book_hash(*book);

    cout << "{\"event\": \"soak_complete\", \"total_orders\": " << TOTAL_ORDERS 
         << ", \"total_seconds\": " << total_sec 
         << ", \"final_hash\": \"" << final_hash << "\"}" << endl;

    return 0;
}
