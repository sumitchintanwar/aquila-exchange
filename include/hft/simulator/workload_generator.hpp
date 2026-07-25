#pragma once

#include <hft/protocol/ouch_format.hpp>
#include <hft/simulator/workload_config.hpp>
#include <hft/utils/zipf_distribution.hpp>
#include <vector>
#include <random>
#include <cstring>
#include <string>
#include <cmath>

namespace hft::core::workload {

class WorkloadGenerator {
public:
    WorkloadGenerator(const WorkloadConfig& config) 
        : config_(config), rng_(config.seed) {
        
        // Pre-allocate to prevent heap fragmentation during massive generation
        buffer_.reserve(config_.num_orders);
        
        // Pre-generate symbol names to avoid string formatting in hot loop
        symbols_.reserve(config_.num_symbols);
        for(size_t i = 0; i < config_.num_symbols; i++) {
            std::string sym = "SYM" + std::to_string(i);
            sym.resize(8, ' ');
            symbols_.push_back(sym);
        }
    }

    void generate() {
        buffer_.clear();

        std::poisson_distribution<int> poisson(config_.poisson_lambda);
        std::normal_distribution<double> normal(config_.price_mean, config_.price_stddev);
        math::zipf_distribution zipf(config_.num_symbols, config_.zipf_alpha);
        std::uniform_int_distribution<int> bool_dist(0, 1);

        uint64_t current_timestamp = 1000000000; // Mock start time

        for (size_t i = 0; i < config_.num_orders; ++i) {
            // 1. Arrival Time (Poisson)
            int orders_this_ms = poisson(rng_);
            if (orders_this_ms == 0) orders_this_ms = 1; // Prevent div by 0
            current_timestamp += (1000000 / orders_this_ms); // nanoseconds advance

            // 2. Symbol Selection (Zipf's Law Contention)
            size_t sym_idx = zipf(rng_);

            // 3. Price (Gaussian BBO Clustering)
            double raw_price = normal(rng_);
            uint32_t price = static_cast<uint32_t>(raw_price * 10000.0);

            // 4. Side & Size
            char side = bool_dist(rng_) ? 'B' : 'S';
            uint32_t shares = 100 * (bool_dist(rng_) ? 1 : 5); // 100 or 500 shares

            // Construct B-OUCH Payload
            ouch::EnterOrder order{};
            order.type = 'O';
            std::string token = "T_" + std::to_string(i);
            token.resize(14, ' ');
            std::memcpy(order.token, token.data(), 14);
            
            order.side = side;
            ouch::set_shares(&order, shares);
            
            // For B-OUCH, stock is 8 bytes
            std::memcpy(order.stock, symbols_[sym_idx].data(), 8);
            
            ouch::set_price(&order, price);
            order.time_in_force = '0'; // DAY
            
            // Unused tracking fields
            std::memset(order.firm, ' ', 4);
            order.display = 'Y';
            order.capacity = 'O';
            order.intermarket_sweep = 'N';
            order.minimum_quantity = 0;
            order.cross_type = 'N';

            buffer_.push_back(order);
        }
    }

    const std::vector<ouch::EnterOrder>& get_buffer() const { return buffer_; }
    
    // For telemetry
    std::vector<size_t> get_symbol_distribution() const {
        std::vector<size_t> counts(config_.num_symbols, 0);
        for(const auto& order : buffer_) {
            for(size_t i = 0; i < symbols_.size(); i++) {
                if(std::memcmp(order.stock, symbols_[i].data(), 8) == 0) {
                    counts[i]++;
                    break;
                }
            }
        }
        return counts;
    }

private:
    WorkloadConfig config_;
    std::mt19937_64 rng_;
    std::vector<ouch::EnterOrder> buffer_;
    std::vector<std::string> symbols_;
};

} // namespace hft::core::workload
