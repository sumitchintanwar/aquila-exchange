#pragma once

#include <cstdlib>
#include <iostream>
#include <random>

namespace hft::core {

/**
 * @brief Singleton Chaos Engineering tool. Injects hard process deaths (std::abort)
 * at randomized instruction ticks to mathematically simulate datacenter power failures.
 */
class FaultInjector {
public:
    static FaultInjector& get() {
        static FaultInjector instance;
        return instance;
    }

    void enable() { enabled_ = true; }
    void disable() { enabled_ = false; }

    void set_random_crash_point(uint64_t min_ticks, uint64_t max_ticks) {
        std::mt19937_64 rng(std::random_device{}());
        std::uniform_int_distribution<uint64_t> dist(min_ticks, max_ticks);
        countdown_ = dist(rng);
        target_ticks_ = countdown_;
        std::cout << "[CHAOS] Fault Injector Armed. Process will die in " << countdown_ << " ticks.\n";
    }

    void set_crash_point(uint64_t exact_ticks) {
        countdown_ = exact_ticks;
        target_ticks_ = countdown_;
        std::cout << "[CHAOS] Fault Injector Armed. Process will die in " << countdown_ << " ticks.\n";
    }

    /**
     * @brief Must be called by the hot-path or WAL thread periodically.
     */
    inline void tick() {
        if (!enabled_) return;

        if (countdown_ == 0) {
            std::cerr << "\n[CHAOS] 💥 BOOM! Simulated Power Failure at tick " << target_ticks_ << " 💥\n";
            std::cerr << "[CHAOS] std::abort() triggered. Process dying instantly.\n\n";
            std::abort(); // Hard termination. No stack unwinding. No buffer flushing.
        }
        countdown_--;
    }

    uint64_t get_target() const { return target_ticks_; }

private:
    FaultInjector() : enabled_(false), countdown_(0), target_ticks_(0) {}
    
    bool enabled_;
    uint64_t countdown_;
    uint64_t target_ticks_;
};

} // namespace hft::core
