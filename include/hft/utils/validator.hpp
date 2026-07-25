#pragma once

#include <hft/utils/config.hpp>
#include <cstdint>
#include <array>
#include <vector>
#include <algorithm>

namespace hft::core {

template <typename Traits = ProductionTraits>
class OrderValidator {
public:
    OrderValidator() {
        valid_clients_.fill(false);
        // Pre-allocate bitset
        seen_order_ids_.resize((Traits::MaxOrderIds / 64) + 1, 0);
    }

    void register_client(uint16_t client_id) {
        if (client_id < Traits::MaxClients) {
            valid_clients_[client_id] = true;
        }
    }

    void add_valid_symbol(const char* symbol_8_bytes) {
        uint64_t sym_val = *reinterpret_cast<const uint64_t*>(symbol_8_bytes);
        active_symbols_.push_back(sym_val);
        std::sort(active_symbols_.begin(), active_symbols_.end());
    }

    inline bool validate_client(uint16_t client_id) const {
        if constexpr (Traits::MaxClients < 65536) {
            return (client_id < Traits::MaxClients) && valid_clients_[client_id];
        } else {
            return valid_clients_[client_id];
        }
    }

    inline bool validate_qty_price(uint32_t qty, uint32_t price) const {
        return ((qty - 1) < Traits::MaxQuantity) & ((price - 1) < Traits::MaxPrice);
    }

    inline bool validate_symbol(const char* symbol_8_bytes) const {
        uint64_t sym_val = *reinterpret_cast<const uint64_t*>(symbol_8_bytes);
        return std::binary_search(active_symbols_.begin(), active_symbols_.end(), sym_val);
    }

    inline bool validate_and_mark_order_id(uint64_t order_id) {
        if (order_id >= Traits::MaxOrderIds) return false;
        
        uint64_t index = order_id / 64;
        uint64_t bit = 1ULL << (order_id % 64);
        
        if (seen_order_ids_[index] & bit) {
            return false; 
        }
        seen_order_ids_[index] |= bit; 
        return true;
    }

    inline bool validate_timestamp(uint64_t order_ts_nanos, uint64_t current_nanos) const {
        uint64_t diff = current_nanos - order_ts_nanos;
        return diff < 500'000'000ULL;
    }

    inline bool validate_all(uint16_t client_id, const char* symbol, uint32_t qty, uint32_t price, 
                             uint64_t order_id, uint64_t order_ts, uint64_t current_ts) {
        return validate_client(client_id) & 
               validate_qty_price(qty, price) & 
               validate_symbol(symbol) & 
               validate_timestamp(order_ts, current_ts) &
               validate_and_mark_order_id(order_id);
    }

private:
    std::array<bool, Traits::MaxClients> valid_clients_;
    std::vector<uint64_t> active_symbols_;
    std::vector<uint64_t> seen_order_ids_;
};

} // namespace hft::core
