#pragma once

#include <hft/utils/synthetic_clock.hpp>
#include <hft/utils/replay_parsers.hpp>
#include <memory>
#include <functional>

namespace hft::core::replay {

class ReplayEngine {
public:
    using PayloadCallback = std::function<void(const std::vector<uint8_t>& payload)>;

    // Speed multiplier: 1.0 = normal, 10.0 = fast, 0.0 = MAX_SPEED (no sleep)
    ReplayEngine(std::unique_ptr<DataSource> source, double speed_multiplier, PayloadCallback callback)
        : source_(std::move(source)), speed_multiplier_(speed_multiplier), callback_(callback), last_historical_time_(0) {}

    void run() {
        if (!source_->has_next()) return;

        // Initialize clock with the first packet's timestamp
        ReplayPacket first = source_->next();
        clock_.set_time(first.historical_timestamp_ns);
        last_historical_time_ = first.historical_timestamp_ns;
        callback_(first.payload);

        // Process remaining packets
        while (source_->has_next()) {
            ReplayPacket packet = source_->next();
            
            uint64_t delta = packet.historical_timestamp_ns - last_historical_time_;
            
            // Dilate time
            clock_.advance(delta, speed_multiplier_);
            
            // Execute
            callback_(packet.payload);
            
            last_historical_time_ = packet.historical_timestamp_ns;
        }
    }

    uint64_t get_final_logical_time() const { return clock_.get_time(); }

private:
    std::unique_ptr<DataSource> source_;
    double speed_multiplier_;
    PayloadCallback callback_;
    SyntheticClock clock_;
    uint64_t last_historical_time_;
};

} // namespace hft::core::replay
