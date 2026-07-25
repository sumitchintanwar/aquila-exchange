#pragma once

#include <cmath>
#include <vector>
#include <random>

namespace hft::core::math {

// Custom Zipf's Law Distribution for Symbol Selection Contention Modeling
class zipf_distribution {
public:
    zipf_distribution(size_t n, double alpha) : n_(n), alpha_(alpha) {
        c_ = 0.0;
        for (size_t i = 1; i <= n_; ++i) {
            c_ += (1.0 / std::pow(static_cast<double>(i), alpha_));
        }
        c_ = 1.0 / c_;
    }

    template<class Generator>
    size_t operator()(Generator& g) {
        std::uniform_real_distribution<double> uniform(0.0, 1.0);
        double z = uniform(g);
        double sum = 0.0;
        
        for (size_t i = 1; i <= n_; ++i) {
            sum += c_ * (1.0 / std::pow(static_cast<double>(i), alpha_));
            if (sum >= z) {
                return i - 1; // 0-indexed
            }
        }
        return n_ - 1;
    }

private:
    size_t n_;
    double alpha_;
    double c_;
};

} // namespace hft::core::math
