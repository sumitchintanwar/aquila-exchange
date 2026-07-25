#pragma once

#include <chrono>
#include <thread>
#include <iostream>

namespace hft::core::replay {

class SyntheticClock {
public:
    SyntheticClock() : current_logical_time_(0) {}

    // Advance the clock based on the historical delta and speed multiplier
    // Returns true if the thread actually slept, false if it executed instantly (MAX_SPEED)
    bool advance(uint64_t historical_delta_ns, double speed_multiplier) {
        if (speed_multiplier <= 0.0) { // MAX_SPEED
            current_logical_time_ += historical_delta_ns;
            return false;
        }

        uint64_t dilated_delta = static_cast<uint64_t>(historical_delta_ns / speed_multiplier);
        
        // Update logical time
        current_logical_time_ += historical_delta_ns;

        // Yield thread to simulate real time passing
        if (dilated_delta > 0) {
            std::this_thread::sleep_for(std::chrono::nanoseconds(dilated_delta));
            return true;
        }
        
        return false;
    }

    uint64_t get_time() const {
        return current_logical_time_;
    }

    void set_time(uint64_t time) {
        current_logical_time_ = time;
    }

private:
    uint64_t current_logical_time_;
};

} // namespace hft::core::replay
