#pragma once

#include <hft/protocol/ouch_format.hpp>
#include <hft/utils/crc32.hpp>
#include <stdexcept>
#include <iostream>

namespace hft::core::ouch {

class OuchValidator {
public:
    enum class ValidationResult {
        VALID,
        INVALID_PRICE,
        INVALID_SHARES,
        INVALID_SIDE
    };

    static ValidationResult validate_enter_order(const EnterOrder* msg) {

        // 2. Validate Bounds
        if (msg->side != 'B' && msg->side != 'S') return ValidationResult::INVALID_SIDE;
        
        uint32_t shares = get_shares(msg);
        if (shares == 0 || shares > 10000000) return ValidationResult::INVALID_SHARES;
        
        uint32_t price = get_price(msg);
        if (price == 0) return ValidationResult::INVALID_PRICE;

        return ValidationResult::VALID;
    }
};

} // namespace hft::core::ouch
