#pragma once

#include <cmath>
#include <random>

namespace hft::core::simulator {

class StochasticPriceEngine {
public:
    StochasticPriceEngine(double initial_price, double mu, double base_sigma)
        : current_price_(initial_price), mu_(mu), base_sigma_(base_sigma), current_sigma_(base_sigma) {}

    // Executes a single discrete time step (e.g., 1 millisecond)
    // Returns the new True Price
    double step(std::mt19937_64& rng, double dt) {
        std::normal_distribution<double> norm(0.0, 1.0);
        double Z = norm(rng);

        // Hawkes Process / News Burst Simulation
        // If we hit a 3-sigma event, trigger a volatility burst
        if (burst_ticks_remaining_ > 0) {
            burst_ticks_remaining_--;
            if (burst_ticks_remaining_ == 0) {
                current_sigma_ = base_sigma_; // Burst over
            }
        } else if (std::abs(Z) > 3.0) {
            // Trigger News Burst! Volatility spikes 100x for 1000 ticks
            current_sigma_ = base_sigma_ * 100.0;
            burst_ticks_remaining_ = 1000;
        }

        // Geometric Brownian Motion Equation
        double drift = (mu_ - 0.5 * current_sigma_ * current_sigma_) * dt;
        double diffusion = current_sigma_ * std::sqrt(dt) * Z;
        
        current_price_ = current_price_ * std::exp(drift + diffusion);
        return current_price_;
    }

    bool is_bursting() const { return burst_ticks_remaining_ > 0; }
    double get_price() const { return current_price_; }

private:
    double current_price_;
    double mu_; // Drift
    double base_sigma_; // Base Volatility
    double current_sigma_;
    int burst_ticks_remaining_{0};
};

} // namespace hft::core::simulator
