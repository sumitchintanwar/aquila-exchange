#pragma once
#include <hft/utils/execution_report.hpp>
#include <hft/matcher/order_book.hpp>
#include <map>
#include <list>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <cstdint>

namespace hft::core {

class ReferenceEngine {
public:
    struct RefOrder {
        uint64_t id;
        uint32_t price;
        uint32_t qty;
        Side side;
    };

    std::vector<ExecutionReport> process_order(RefOrder incoming) {
        std::vector<ExecutionReport> reports;

        if (incoming.side == Side::BUY) {
            match(incoming, asks_, reports, true);
            if (incoming.qty > 0) {
                bids_[incoming.price].push_back(incoming);
                auto it = bids_[incoming.price].end();
                --it;
                lookup_[incoming.id] = {incoming.price, incoming.side, it};
            }
        } else {
            match(incoming, bids_, reports, false);
            if (incoming.qty > 0) {
                asks_[incoming.price].push_back(incoming);
                auto it = asks_[incoming.price].end();
                --it;
                lookup_[incoming.id] = {incoming.price, incoming.side, it};
            }
        }
        return reports;
    }

    std::vector<ExecutionReport> cancel_order(uint64_t id) {
        std::vector<ExecutionReport> reports;
        auto it = lookup_.find(id);
        if (it != lookup_.end()) {
            auto& loc = it->second;
            if (loc.side == Side::BUY) {
                bids_[loc.price].erase(loc.list_it);
                if (bids_[loc.price].empty()) bids_.erase(loc.price);
            } else {
                asks_[loc.price].erase(loc.list_it);
                if (asks_[loc.price].empty()) asks_.erase(loc.price);
            }
            
            reports.push_back({id, 0, 0, 0, ExecType::CANCELED});
            lookup_.erase(it);
        }
        return reports;
    }

    uint32_t best_bid() const {
        if (bids_.empty()) return 0;
        return bids_.begin()->first;
    }

    uint32_t best_ask() const {
        if (asks_.empty()) return UINT32_MAX;
        return asks_.begin()->first;
    }

    uint64_t total_resting_qty() const {
        uint64_t total = 0;
        for (const auto& [px, list] : bids_) {
            for (const auto& o : list) total += o.qty;
        }
        for (const auto& [px, list] : asks_) {
            for (const auto& o : list) total += o.qty;
        }
        return total;
    }

private:
    template<typename MapType>
    void match(RefOrder& incoming, MapType& opp_book, std::vector<ExecutionReport>& reports, bool is_buy) {
        auto it = opp_book.begin();
        while (it != opp_book.end() && incoming.qty > 0) {
            uint32_t best_px = it->first;
            
            // Price condition
            if (is_buy && incoming.price < best_px) break;
            if (!is_buy && incoming.price > best_px) break;
            
            auto& list = it->second;
            auto list_it = list.begin();
            
            while (list_it != list.end() && incoming.qty > 0) {
                RefOrder& resting = *list_it;
                uint32_t match_qty = std::min(incoming.qty, resting.qty);
                
                incoming.qty -= match_qty;
                resting.qty -= match_qty;
                
                reports.push_back({
                    incoming.id, match_qty, best_px, incoming.qty,
                    incoming.qty == 0 ? ExecType::COMPLETE_FILL : ExecType::PARTIAL_FILL
                });
                
                reports.push_back({
                    resting.id, match_qty, best_px, resting.qty,
                    resting.qty == 0 ? ExecType::COMPLETE_FILL : ExecType::PARTIAL_FILL
                });
                
                if (resting.qty == 0) {
                    lookup_.erase(resting.id);
                    list_it = list.erase(list_it);
                } else {
                    ++list_it;
                }
            }
            
            if (list.empty()) {
                it = opp_book.erase(it);
            } else {
                ++it;
            }
        }
    }

    // std::greater for bids (highest first)
    std::map<uint32_t, std::list<RefOrder>, std::greater<uint32_t>> bids_;
    // std::less for asks (lowest first)
    std::map<uint32_t, std::list<RefOrder>, std::less<uint32_t>> asks_;

    struct OrderLocation {
        uint32_t price;
        Side side;
        std::list<RefOrder>::iterator list_it;
    };
    std::unordered_map<uint64_t, OrderLocation> lookup_;
};

} // namespace hft::core
