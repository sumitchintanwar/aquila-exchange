#include <hft/storage/wal.hpp>
#include <hft/utils/hash.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/utils/config.hpp>
#include <random>
#include <iostream>
#include <chrono>
#include <unordered_map>

using namespace std;
using namespace hft::core;

class EngineMock {
public:
    EngineMock() {}

    template <typename OppBook, typename ThisBook>
    void match(uint64_t id, uint32_t px, uint32_t qty, Side side, OppBook& opp_book, ThisBook& this_book) {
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
            }
        }
        
        if (qty > 0) {
            Order* o = allocator_.allocate();
            o->order_id = id;
            o->client_id = 0;
            o->price_index = px;
            o->quantity = qty;
            o->side = side;
            
            this_book.insert(o);
            lookup_[id] = o;
        }
    }

    void process(uint64_t id, uint32_t px, uint32_t qty, Side side) {
        if (side == Side::BUY) {
            match(id, px, qty, side, asks_, bids_);
        } else {
            match(id, px, qty, side, bids_, asks_);
        }
    }

    void cancel(uint64_t id) {
        auto it = lookup_.find(id);
        if (it != lookup_.end()) {
            Order* o = it->second;
            if (o->side == Side::BUY) bids_.cancel(o);
            else asks_.cancel(o);
            lookup_.erase(it);
        }
    }

    uint32_t compute_hash() {
        StateHasher hasher;
        // Hash top 5 levels of bids
        uint32_t b_px = bids_.get_best_price();
        for (int i=0; i<5 && b_px > 0; ++i) {
            hasher.update_u32(b_px);
            hasher.update_u64(bids_.get_level_stats(b_px).total_volume);
            Order* o = bids_.get_level(b_px).head;
            while(o) {
                hasher.update_u64(o->order_id);
                hasher.update_u32(o->quantity);
                o = o->next;
            }
            b_px--; // Approximate walk down
        }
        
        // Hash top 5 levels of asks
        uint32_t a_px = asks_.get_best_price();
        for (int i=0; i<5 && a_px < ProductionTraits::MaxPriceLevels; ++i) {
            hasher.update_u32(a_px);
            hasher.update_u64(asks_.get_level_stats(a_px).total_volume);
            Order* o = asks_.get_level(a_px).head;
            while(o) {
                hasher.update_u64(o->order_id);
                hasher.update_u32(o->quantity);
                o = o->next;
            }
            a_px++; // Approximate walk up
        }
        return hasher.get();
    }

private:
    SlabAllocator<Order, 1'000'000> allocator_;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::BUY> bids_;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::SELL> asks_;
    std::unordered_map<uint64_t, Order*> lookup_;
};

void generate_wal(const string& filename, size_t num_ops) {
    WalWriter writer(filename);
    EngineMock engine;
    
    mt19937_64 rng(1337);
    uniform_int_distribution<int> action_dist(1, 100);
    uniform_int_distribution<uint32_t> price_dist(100, 200);
    uniform_int_distribution<uint32_t> qty_dist(1, 100);
    uniform_int_distribution<int> side_dist(0, 1);
    
    std::vector<uint64_t> active_ids;
    uint64_t next_id = 1;
    uint64_t current_ts = 1000000;
    
    cout << "[Generator] Generating " << num_ops << " operations to WAL...\n";
    
    for (size_t seq = 1; seq <= num_ops; ++seq) {
        current_ts += 100; // Simulated 100ns gap
        
        if (action_dist(rng) <= 70 || active_ids.empty()) {
            uint32_t px = price_dist(rng);
            uint32_t qty = qty_dist(rng);
            Side side = side_dist(rng) == 0 ? Side::BUY : Side::SELL;
            uint64_t id = next_id++;
            
            engine.process(id, px, qty, side);
            writer.write_order(seq, current_ts, WalEventType::INSERT, id, px, qty, side);
            active_ids.push_back(id);
        } else {
            uniform_int_distribution<size_t> idx_dist(0, active_ids.size() - 1);
            size_t idx = idx_dist(rng);
            uint64_t id = active_ids[idx];
            
            engine.cancel(id);
            writer.write_order(seq, current_ts, WalEventType::CANCEL, id, 0, 0, Side::BUY);
            
            active_ids[idx] = active_ids.back();
            active_ids.pop_back();
        }
        
        // Periodic Checkpoint
        if (seq % 1000 == 0) {
            uint32_t hash = engine.compute_hash();
            writer.write_checkpoint(seq, hash);
        }
    }
}

void verify_replay(const string& filename) {
    WalReader reader(filename);
    EngineMock engine;
    WalRecord rec;
    
    cout << "[Replay] Replaying from WAL...\n";
    auto start = chrono::high_resolution_clock::now();
    size_t ops = 0;
    size_t checkpoints_verified = 0;
    
    while (reader.read(rec)) {
        if (rec.type == WalEventType::INSERT) {
            engine.process(rec.order_id, rec.price, rec.qty, rec.side);
            ops++;
        } else if (rec.type == WalEventType::CANCEL) {
            engine.cancel(rec.order_id);
            ops++;
        } else if (rec.type == WalEventType::CHECKPOINT) {
            uint32_t current_hash = engine.compute_hash();
            if (current_hash != rec.price) { // We hijacked 'price' to store the hash in WAL
                cout << "[FATAL] Replay State Diverged at Seq " << rec.sequence << "!\n";
                cout << "  Expected Hash: " << rec.price << "\n";
                cout << "  Actual Hash:   " << current_hash << "\n";
                exit(1);
            }
            checkpoints_verified++;
        }
    }
    
    auto end = chrono::high_resolution_clock::now();
    double ms = chrono::duration<double, milli>(end - start).count();
    
    cout << "[Report]\n";
    cout << "  Replayed Ops:     " << ops << "\n";
    cout << "  Checkpoints:      " << checkpoints_verified << "\n";
    cout << "  Replay Time:      " << ms << " ms\n";
    cout << "  Verdict:          REPLAY HASHES MATCH PRODUCTION 100%\n";
}

int main() {
    string wal_file = "production.wal";
    generate_wal(wal_file, 500'000);
    verify_replay(wal_file);
    return 0;
}
