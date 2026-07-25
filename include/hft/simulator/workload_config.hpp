#pragma once

#include <string>
#include <iostream>

namespace hft::core::workload {

struct WorkloadConfig {
    uint64_t seed = 42;
    size_t num_orders = 1000000;
    
    // Poisson: average orders per ms
    double poisson_lambda = 100.0;
    
    // Gaussian: mean price, std_dev price
    double price_mean = 150.0;
    double price_stddev = 1.0;
    
    // Zipf: number of symbols, skew alpha
    size_t num_symbols = 100;
    double zipf_alpha = 1.5; 
};

// Ultra-lightweight JSON/CSV parser mock
// In production, this would read from std::ifstream
class ConfigParser {
public:
    static WorkloadConfig parse_json(const std::string& /*json_str*/) {
        // Simulated parsing
        WorkloadConfig config;
        config.num_orders = 10000000; // 10 million for extreme stress
        config.zipf_alpha = 2.0;      // Extreme contention (80% traffic to top symbol)
        return config;
    }
    
    static WorkloadConfig parse_csv(const std::string& /*csv_str*/) {
        return WorkloadConfig();
    }
};

} // namespace hft::core::workload
