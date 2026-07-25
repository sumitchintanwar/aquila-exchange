#pragma once

#include <hft/risk/risk_profile.hpp>
#include <hft/risk/risk_rate_limit.hpp>
#include <hft/risk/risk_bloom.hpp>
#include <hft/protocol/ouch_format.hpp>
#include <array>

namespace hft::core::risk {

constexpr int MAX_CLIENTS = 256;

struct alignas(64) ClientHotContext {
    RiskProfile profile;
    RateLimiter rate_limiter;
};
static_assert(sizeof(ClientHotContext) == 64, "ClientHotContext must fit in one cache line");

class PreTradeRiskGateway {
public:
    PreTradeRiskGateway() {
        for (int i = 0; i < MAX_SYMBOLS; i++) {
            last_traded_price_[i] = 0;
        }
    }

    RiskProfile& get_profile(uint8_t client_id) {
        return hot_contexts_[client_id].profile;
    }

    RiskProfileCold& get_profile_cold(uint8_t client_id) {
        return cold_profiles_[client_id];
    }

    RateLimiter& get_rate_limiter(uint8_t client_id) {
        return hot_contexts_[client_id].rate_limiter;
    }

    void update_ltp(uint32_t symbol_id, uint32_t price) {
        last_traded_price_[symbol_id] = price;
    }

    // Returns '0' if valid, or a B-OUCH Reject Reason Code (e.g. 'M', 'R')
    char validate_order(uint8_t client_id, const ouch::EnterOrder* order, uint32_t symbol_id, uint64_t current_tick) {
        ClientHotContext& hot = hot_contexts_[client_id];
        
        // 1. Symbol Authorization
        if (!cold_profiles_[client_id].authorized_symbols[symbol_id]) return 'S'; // Invalid Symbol

        uint32_t shares = ouch::get_shares(order);
        uint32_t price = ouch::get_price(order);

        // 2. Max Quantity
        if (shares > hot.profile.max_shares_per_order) return 'Q'; // Exceeds Max Shares

        // 3. Max Notional
        if (static_cast<uint64_t>(shares) * price > hot.profile.max_notional_per_order) return 'N'; // Exceeds Max Notional

        // 4. Rate Limiting
        if (!hot.rate_limiter.consume(current_tick)) return 'R'; // Rate Limit Exceeded

        // 5. Fat Finger (Price Band 5%)
        uint32_t ltp = last_traded_price_[symbol_id];
        if (ltp > 0) { // Only check if market is open and has traded
            uint32_t band = ltp / 20; // 5%
            if (price < (ltp - band) || price > (ltp + band)) return 'F'; // Fat Finger
        }

        // 6. Duplicate Detection
        if (duplicate_detectors_[client_id].is_duplicate(order->token)) return 'D'; // Duplicate Order Token

        // 7. Position Limits (Optimistic reservation)
        int64_t exposure = (order->side == 'B') ? shares : -static_cast<int64_t>(shares);
        int64_t projected_position = hot.profile.current_position + exposure;
        
        if (projected_position > hot.profile.max_net_long_position || projected_position < -hot.profile.max_net_short_position) {
            return 'M'; // Margin / Position Exceeded
        }

        // Reserving the position optimistically. If cancelled, it must be refunded later.
        hot.profile.current_position = projected_position;

        return '\0'; // VALID!
    }

private:
    std::array<ClientHotContext, MAX_CLIENTS> hot_contexts_;
    std::array<RiskProfileCold, MAX_CLIENTS> cold_profiles_;
    std::array<DuplicateDetector, MAX_CLIENTS> duplicate_detectors_;
    std::array<uint32_t, MAX_SYMBOLS> last_traded_price_;
};

} // namespace hft::core::risk
