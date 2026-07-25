#pragma once
#include <cstdint>
#include <vector>
#include <random>
#include <algorithm>
#include <hft/protocol/ouch_format.hpp>
#include <iostream>

namespace exchange {
namespace simulator {

enum class MarketRegime {
    NORMAL,
    VOLATILITY_SPIKE,
    LIQUIDITY_DROUGHT
};

class RegimeEngine {
public:
    MarketRegime current_regime = MarketRegime::NORMAL;
    uint32_t bbo_bid = 10000; // 100.00
    uint32_t bbo_ask = 10001; // 100.01

    void set_regime(MarketRegime regime) {
        current_regime = regime;
    }
};

// Base Agent
class Agent {
protected:
    std::mt19937_64 rng;
    RegimeEngine* regime;
    uint64_t next_order_token = 1;

public:
    Agent(uint64_t seed, RegimeEngine* r) : rng(seed), regime(r) {}
    virtual ~Agent() = default;
    
    virtual void tick(std::vector<hft::core::ouch::EnterOrder>& out_buffer, uint64_t current_time) = 0;
};

// Market Maker: Quotes passive limit orders. Cancels on volatility.
class MarketMakerAgent : public Agent {
private:
    std::uniform_int_distribution<uint32_t> spread_dist{1, 5};
public:
    MarketMakerAgent(uint64_t seed, RegimeEngine* r) : Agent(seed, r) {}

    void tick(std::vector<hft::core::ouch::EnterOrder>& out_buffer, uint64_t current_time) override {
        if (regime->current_regime == MarketRegime::LIQUIDITY_DROUGHT) {
            // Flash crash - pull quotes (simulate by doing nothing/sending cancels)
            return; 
        }

        uint32_t spread = spread_dist(rng);
        if (regime->current_regime == MarketRegime::VOLATILITY_SPIKE) {
            spread *= 5; // Widen spread
        }

        // Post passive bid
        hft::core::ouch::EnterOrder bid;
        bid.type = 'O';
        snprintf(bid.token, 14, "%013llu", (unsigned long long)next_order_token++);
        bid.side = 'B';
        bid.shares = 100;
        bid.symbol[0] = 'A'; bid.symbol[1] = 'A'; bid.symbol[2] = 'P'; bid.symbol[3] = 'L';
        for(int i=4;i<8;++i) bid.symbol[i] = ' ';
        bid.price = regime->bbo_bid - spread;
        bid.tif = 'D';
        
        // Post passive ask
        hft::core::ouch::EnterOrder ask = bid;
        snprintf(ask.token, 14, "%013llu", (unsigned long long)next_order_token++);
        ask.side = 'S';
        ask.price = regime->bbo_ask + spread;

        out_buffer.push_back(bid);
        out_buffer.push_back(ask);
    }
};

// Arbitrage Sniper: Fires massive micro-bursts of market orders when volatility spikes
class ArbitrageAgent : public Agent {
public:
    ArbitrageAgent(uint64_t seed, RegimeEngine* r) : Agent(seed, r) {}

    void tick(std::vector<hft::core::ouch::EnterOrder>& out_buffer, uint64_t current_time) override {
        if (regime->current_regime == MarketRegime::VOLATILITY_SPIKE || 
            regime->current_regime == MarketRegime::LIQUIDITY_DROUGHT) {
            
            // Fire microburst of aggressive IOC orders
            for (int i = 0; i < 10; ++i) {
                hft::core::ouch::EnterOrder aggressor;
                aggressor.type = 'O';
                snprintf(aggressor.token, 14, "%013llu", (unsigned long long)next_order_token++);
                aggressor.side = 'S'; // Slam the bid
                aggressor.shares = 1000;
                aggressor.symbol[0] = 'A'; aggressor.symbol[1] = 'A'; aggressor.symbol[2] = 'P'; aggressor.symbol[3] = 'L';
                for(int k=4;k<8;++k) aggressor.symbol[k] = ' ';
                aggressor.price = regime->bbo_bid - 50; // aggressively cross the book
                aggressor.tif = 'I'; // IOC
                
                out_buffer.push_back(aggressor);
            }
        }
    }
};

// Retail: Random noise
class RetailAgent : public Agent {
private:
    std::uniform_int_distribution<uint32_t> price_dist{9900, 10100};
    std::uniform_int_distribution<int> side_dist{0, 1};
public:
    RetailAgent(uint64_t seed, RegimeEngine* r) : Agent(seed, r) {}

    void tick(std::vector<hft::core::ouch::EnterOrder>& out_buffer, uint64_t current_time) override {
        hft::core::ouch::EnterOrder order;
        order.type = 'O';
        snprintf(order.token, 14, "%013llu", (unsigned long long)next_order_token++);
        order.side = side_dist(rng) == 0 ? 'B' : 'S';
        order.shares = 50;
        order.symbol[0] = 'A'; order.symbol[1] = 'A'; order.symbol[2] = 'P'; order.symbol[3] = 'L';
        for(int k=4;k<8;++k) order.symbol[k] = ' ';
        order.price = price_dist(rng);
        order.tif = 'D';
        
        out_buffer.push_back(order);
    }
};

class SimulationOrchestrator {
public:
    RegimeEngine regime;
    std::vector<Agent*> agents;
    std::vector<hft::core::ouch::EnterOrder> payload;

    SimulationOrchestrator() {
        // Instantiate agent pool
        agents.push_back(new MarketMakerAgent(1337, &regime));
        agents.push_back(new MarketMakerAgent(7331, &regime));
        agents.push_back(new ArbitrageAgent(1010, &regime));
        for (int i = 0; i < 5; ++i) {
            agents.push_back(new RetailAgent(888 + i, &regime));
        }
    }

    ~SimulationOrchestrator() {
        for (auto a : agents) delete a;
    }

    void generate_payload(size_t ticks) {
        payload.reserve(ticks * agents.size() * 2);
        for (size_t i = 0; i < ticks; ++i) {
            // Trigger macroeconomic events
            if (i == ticks / 4) {
                regime.set_regime(MarketRegime::VOLATILITY_SPIKE);
            } else if (i == ticks / 2) {
                regime.set_regime(MarketRegime::LIQUIDITY_DROUGHT); // Flash crash
            } else if (i == (ticks / 4) * 3) {
                regime.set_regime(MarketRegime::NORMAL); // Recovery
            }

            // Tick all agents
            for (auto a : agents) {
                a->tick(payload, i);
            }
        }
    }
};

} // namespace simulator
} // namespace exchange
