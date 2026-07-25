#pragma once

#include <hft/simulator/simulator_price.hpp>
#include <hft/simulator/simulator_agents.hpp>
#include <hft/protocol/ouch_format.hpp>
#include <vector>
#include <memory>
#include <random>

namespace hft::core::simulator {

class ExchangeSimulator {
public:
    ExchangeSimulator(uint64_t seed, double initial_price, double dt)
        : rng_(seed), price_engine_(initial_price, 0.0, 0.20), dt_(dt) {
        
        // Pre-allocate a massive buffer to avoid dynamic allocation during generation
        order_buffer_.reserve(1000000);
    }

    void add_agent(std::unique_ptr<Agent> agent) {
        agents_.push_back(std::move(agent));
    }

    // Advance the simulation by 1 tick
    void tick() {
        double true_price = price_engine_.step(rng_, dt_);
        bool is_bursting = price_engine_.is_bursting();

        for (auto& agent : agents_) {
            agent->tick(rng_, true_price, is_bursting, order_buffer_);
        }
    }

    const std::vector<ouch::EnterOrder>& get_orders() const {
        return order_buffer_;
    }

    void clear_buffer() {
        order_buffer_.clear();
    }

private:
    std::mt19937_64 rng_;
    StochasticPriceEngine price_engine_;
    double dt_;
    std::vector<std::unique_ptr<Agent>> agents_;
    std::vector<ouch::EnterOrder> order_buffer_;
};

} // namespace hft::core::simulator
