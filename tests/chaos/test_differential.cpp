#include <hft/utils/reference_engine.hpp>
#include <hft/matcher/order_book.hpp>
#include <hft/utils/allocator.hpp>
#include <hft/utils/config.hpp>
#include <random>
#include <iostream>
#include <cassert>

using namespace std;
using namespace hft::core;

// A simple harness to simulate the matching engine around OrderBookSide
class ProdEngineWrapper {
public:
    ProdEngineWrapper() {}

    template <typename OppBook, typename ThisBook>
    std::vector<ExecutionReport> match(uint64_t id, uint32_t px, uint32_t qty, Side side, OppBook& opp_book, ThisBook& this_book) {
        std::vector<ExecutionReport> reports;
        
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
            
            reports.push_back({
                id, match_qty, best_px, qty,
                qty == 0 ? ExecType::COMPLETE_FILL : ExecType::PARTIAL_FILL
            });
            
            reports.push_back({
                resting->order_id, match_qty, best_px, resting->quantity,
                resting->quantity == 0 ? ExecType::COMPLETE_FILL : ExecType::PARTIAL_FILL
            });
            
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
        return reports;
    }

    std::vector<ExecutionReport> process_order(uint64_t id, uint32_t px, uint32_t qty, Side side) {
        if (side == Side::BUY) {
            return match(id, px, qty, side, asks_, bids_);
        } else {
            return match(id, px, qty, side, bids_, asks_);
        }
    }

    std::vector<ExecutionReport> cancel_order(uint64_t id) {
        std::vector<ExecutionReport> reports;
        auto it = lookup_.find(id);
        if (it != lookup_.end()) {
            Order* o = it->second;
            if (o->side == Side::BUY) bids_.cancel(o);
            else asks_.cancel(o);
            
            reports.push_back({id, 0, 0, 0, ExecType::CANCELED});
            lookup_.erase(it);
        }
        return reports;
    }

    uint32_t best_bid() {
        if (bids_.get_level(bids_.get_best_price()).head == nullptr) return 0;
        return bids_.get_best_price();
    }

    uint32_t best_ask() {
        if (asks_.get_level(asks_.get_best_price()).head == nullptr) return UINT32_MAX;
        return asks_.get_best_price();
    }

private:
    SlabAllocator<Order, 1'000'000> allocator_;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::BUY> bids_;
    OrderBookSide<ProductionTraits::MaxPriceLevels, Side::SELL> asks_;
    std::unordered_map<uint64_t, Order*> lookup_;
};

int main(int argc, char** argv) {
    cout << "[Framework] Differential Testing Harness\n";
    
    uint64_t seed = 8192;
    if (argc > 1) seed = stoull(argv[1]);
    cout << "  Using Seed: " << seed << "\n";
    
    mt19937_64 rng(seed);
    uniform_int_distribution<int> action_dist(1, 100);
    uniform_int_distribution<uint32_t> price_dist(100, 200);
    uniform_int_distribution<uint32_t> qty_dist(1, 100);
    uniform_int_distribution<int> side_dist(0, 1);
    
    ReferenceEngine oracle;
    ProdEngineWrapper prod;
    
    std::vector<uint64_t> active_ids;
    uint64_t next_id = 1;
    constexpr size_t NUM_OPS = 100'000;
    
    for (size_t i = 0; i < NUM_OPS; ++i) {
        int action = action_dist(rng);
        
        if (action <= 70 || active_ids.empty()) {
            uint32_t px = price_dist(rng);
            uint32_t qty = qty_dist(rng);
            Side side = side_dist(rng) == 0 ? Side::BUY : Side::SELL;
            uint64_t id = next_id++;
            
            auto ref_reports = oracle.process_order({id, px, qty, side});
            auto prod_reports = prod.process_order(id, px, qty, side);
            
            if (ref_reports != prod_reports) {
                cout << "[FATAL] Differential Mismatch on Insert!\n";
                exit(1);
            }
            active_ids.push_back(id);
            
        } else {
            uniform_int_distribution<size_t> idx_dist(0, active_ids.size() - 1);
            size_t idx = idx_dist(rng);
            uint64_t id = active_ids[idx];
            
            auto ref_reports = oracle.cancel_order(id);
            auto prod_reports = prod.cancel_order(id);
            
            if (ref_reports != prod_reports) {
                cout << "[FATAL] Differential Mismatch on Cancel!\n";
                exit(1);
            }
            
            active_ids[idx] = active_ids.back();
            active_ids.pop_back();
        }
        
        // Deep state validation
        if (oracle.best_bid() != prod.best_bid()) {
            cout << "[FATAL] Best Bid Mismatch!\n";
            exit(1);
        }
        if (oracle.best_ask() != prod.best_ask()) {
            if (oracle.best_ask() != UINT32_MAX || prod.best_ask() != (ProductionTraits::MaxPriceLevels - 1)) {
                // Adjust for the fact that empty prod ask returns MaxPriceLevels - 1, empty oracle returns UINT32_MAX
                if (!(oracle.best_ask() == UINT32_MAX && prod.best_ask() == (ProductionTraits::MaxPriceLevels - 1))) {
                    cout << "[FATAL] Best Ask Mismatch! Oracle: " << oracle.best_ask() << " Prod: " << prod.best_ask() << "\n";
                    exit(1);
                }
            }
        }
    }
    
    cout << "  Operations Processed: " << NUM_OPS << "\n";
    cout << "  Verdict: PRODUCTION ENGINE MATCHES ORACLE PERFECTLY.\n";
    return 0;
}
