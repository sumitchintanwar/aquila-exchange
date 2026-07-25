#pragma once

#include <hft/net/spsc_queue.hpp>
#include <hft/utils/config.hpp>
#include <vector>
#include <memory>

namespace hft::core {

struct OrderMsg {
    uint64_t symbol;
    uint64_t order_id;
    uint32_t price;
    uint32_t quantity;
    uint8_t side;
    uint8_t is_cancel;
};

template<typename Traits = ProductionTraits>
class ShardedRouter {
public:
    ShardedRouter() {
        for (size_t i = 0; i < Traits::NumShards; ++i) {
            queues_[i] = std::make_unique<SPSCRingBuffer<OrderMsg, Traits::SpscQueueSize>>();
        }
    }

    // Deterministic static hashing based on symbol
    inline uint32_t get_shard_id(uint64_t symbol) const {
        return (symbol ^ (symbol >> 32)) % Traits::NumShards;
    }

    inline void route(const OrderMsg& msg) {
        uint32_t shard = get_shard_id(msg.symbol);
        auto* queue = queues_[shard].get();
        
        size_t spin_count = 0;
        constexpr size_t MAX_SPINS = 10'000'000;
        
        while (!queue->push(msg)) {
            SPSCRingBuffer<OrderMsg, Traits::SpscQueueSize>::spin_wait();
            if (++spin_count > MAX_SPINS) {
                throw std::runtime_error("Consumer Thread Livelock / Death Detected");
            }
        }
    }

    SPSCRingBuffer<OrderMsg, Traits::SpscQueueSize>* get_queue(size_t shard_id) {
        return queues_[shard_id].get();
    }

private:
    std::unique_ptr<SPSCRingBuffer<OrderMsg, Traits::SpscQueueSize>> queues_[Traits::NumShards];
};

} // namespace hft::core
