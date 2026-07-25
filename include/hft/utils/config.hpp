#pragma once

#include <cstdint>
#include <cstddef>

namespace hft::core {

template <
    size_t _MaxClients,
    size_t _MaxSymbols,
    size_t _MaxOrderIds,
    size_t _MaxPriceLevels,
    size_t _SpscQueueSize,
    size_t _NumShards,
    uint32_t _MaxQuantity,
    uint32_t _MaxPrice
>
struct ExchangeTraits {
    static constexpr size_t MaxClients = _MaxClients;
    static constexpr size_t MaxSymbols = _MaxSymbols;
    static constexpr size_t MaxOrderIds = _MaxOrderIds;
    static constexpr size_t MaxPriceLevels = _MaxPriceLevels;
    static constexpr size_t SpscQueueSize = _SpscQueueSize;
    static constexpr size_t NumShards = _NumShards;
    static constexpr uint32_t MaxQuantity = _MaxQuantity;
    static constexpr uint32_t MaxPrice = _MaxPrice;
};

// Extremely tight, low-memory configuration for fast CI/CD Unit Testing
using TestingTraits = ExchangeTraits<
    100,         // MaxClients
    100,         // MaxSymbols
    100'000,     // MaxOrderIds
    100,         // MaxPriceLevels
    1024,        // SpscQueueSize
    2,           // NumShards
    10'000,      // MaxQuantity
    10'000       // MaxPrice
>;

// Full production capacity limits mapping exactly to the real world engine limits
using ProductionTraits = ExchangeTraits<
    65536,       // MaxClients
    8192,        // MaxSymbols
    10'000'000,  // MaxOrderIds
    10'000,      // MaxPriceLevels
    65536,       // SpscQueueSize
    4,           // NumShards
    1'000'000,   // MaxQuantity
    1'000'000'000// MaxPrice
>;

} // namespace hft::core
