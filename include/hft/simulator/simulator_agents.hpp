#pragma once

#include <hft/protocol/ouch_format.hpp>
#include <vector>
#include <random>
#include <cstring>
#include <string>

namespace hft::core::simulator {

class Agent {
public:
    virtual ~Agent() = default;
    virtual void tick(std::mt19937_64& rng, double true_price, bool is_bursting, std::vector<ouch::EnterOrder>& out_buffer) = 0;
protected:
    void build_order(ouch::EnterOrder& out, const char* token, uint32_t shares, uint32_t price, char side, char tif) {
        std::memcpy(out.token, token, 14);
        ouch::set_shares(&out, shares);
        ouch::set_price(&out, price);
        out.side = side;
        out.time_in_force = tif;
    }
};

class MarketMaker : public Agent {
public:
    MarketMaker(std::string prefix, double spread_cents) 
        : prefix_(prefix), spread_cents_(spread_cents) {}

    void tick(std::mt19937_64& rng, double true_price, bool is_bursting, std::vector<ouch::EnterOrder>& out_buffer) override {
        // Simple MM: Fire a bid and ask around true price
        // If bursting, widen spread 10x
        double active_spread = is_bursting ? spread_cents_ * 10.0 : spread_cents_;
        
        uint32_t bid_price = static_cast<uint32_t>((true_price - (active_spread / 2.0)) * 10000.0);
        uint32_t ask_price = static_cast<uint32_t>((true_price + (active_spread / 2.0)) * 10000.0);

        ouch::EnterOrder bid{}, ask{};
        std::string bid_token = prefix_ + "_B_" + std::to_string(rng() % 10000);
        std::string ask_token = prefix_ + "_A_" + std::to_string(rng() % 10000);
        bid_token.resize(14, ' ');
        ask_token.resize(14, ' ');

        build_order(bid, bid_token.c_str(), 100, bid_price, 'B', '0'); // DAY
        build_order(ask, ask_token.c_str(), 100, ask_price, 'S', '0'); // DAY

        out_buffer.push_back(bid);
        out_buffer.push_back(ask);
    }
private:
    std::string prefix_;
    double spread_cents_;
};

class HftSniper : public Agent {
public:
    void tick(std::mt19937_64& rng, double true_price, bool is_bursting, std::vector<ouch::EnterOrder>& out_buffer) override {
        // Snipe only during bursts
        if (!is_bursting) return;

        // 10% chance to fire a massive IOC per tick during a burst
        if (rng() % 100 > 10) return;

        uint32_t price = static_cast<uint32_t>(true_price * 10000.0);
        char side = (rng() % 2 == 0) ? 'B' : 'S';

        ouch::EnterOrder ioc{};
        std::string token = "SNIPE_" + std::to_string(rng() % 1000000);
        token.resize(14, ' ');

        // Massive quantity, IOC
        build_order(ioc, token.c_str(), 5000, price, side, '3'); // IOC
        
        out_buffer.push_back(ioc);
    }
};

class NoiseTrader : public Agent {
public:
    void tick(std::mt19937_64& rng, double true_price, bool, std::vector<ouch::EnterOrder>& out_buffer) override {
        // 5% chance to fire a random order per tick
        if (rng() % 100 > 5) return;

        // Price is random uniform +/- 10 cents from true price
        std::uniform_real_distribution<double> dist(-0.10, 0.10);
        uint32_t price = static_cast<uint32_t>((true_price + dist(rng)) * 10000.0);
        char side = (rng() % 2 == 0) ? 'B' : 'S';

        ouch::EnterOrder order{};
        std::string token = "NOISE_" + std::to_string(rng() % 1000000);
        token.resize(14, ' ');

        build_order(order, token.c_str(), 50 + (rng() % 50), price, side, '0'); // DAY
        
        out_buffer.push_back(order);
    }
};

} // namespace hft::core::simulator
