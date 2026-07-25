#pragma once
#include <vector>
#include <random>
#include <cstdint>
#include <hft/matcher/order_book.hpp>

namespace hft::performance {

// Pre-computed, deterministic operations array to ensure PRNG overhead
// never pollutes the CPU cycle timer in the microbenchmarks.
struct BenchOperation {
    uint64_t id;
    uint32_t px;
    uint32_t qty;
    hft::core::Side side;
    bool is_cancel;
};

class ConfigurableWorkload {
public:
    static std::vector<BenchOperation> generate_poisson_burst(uint64_t seed, size_t count) {
        std::mt19937_64 gen(seed); // Deterministic execution guarantee
        std::uniform_int_distribution<uint32_t> price_dist(1000, 1100);
        std::uniform_int_distribution<uint32_t> qty_dist(1, 100);
        std::uniform_int_distribution<uint32_t> side_dist(0, 1);
        std::uniform_int_distribution<uint32_t> cancel_dist(0, 100);
        
        std::vector<BenchOperation> ops;
        ops.reserve(count);
        
        uint64_t next_id = 1;
        std::vector<uint64_t> active_ids;
        active_ids.reserve(count);
        
        for (size_t i = 0; i < count; ++i) {
            bool cancel = (!active_ids.empty()) && (cancel_dist(gen) < 30); // 30% cancel rate
            
            if (cancel) {
                // Pick random active order to cancel
                std::uniform_int_distribution<size_t> idx_dist(0, active_ids.size() - 1);
                size_t idx = idx_dist(gen);
                uint64_t cancel_id = active_ids[idx];
                
                ops.push_back({cancel_id, 0, 0, hft::core::Side::BUY, true});
                
                // Remove from active (swap and pop for O(1))
                active_ids[idx] = active_ids.back();
                active_ids.pop_back();
            } else {
                uint64_t id = next_id++;
                ops.push_back({id, price_dist(gen), qty_dist(gen), 
                              static_cast<hft::core::Side>(side_dist(gen)), false});
                active_ids.push_back(id);
            }
        }
        
        return ops;
    }
};

} // namespace hft::performance
