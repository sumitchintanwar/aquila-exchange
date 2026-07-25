#pragma once
#include <cstdint>

namespace hft::core {

enum class ExecType : uint8_t {
    PARTIAL_FILL,
    COMPLETE_FILL,
    CANCELED
};

struct ExecutionReport {
    uint64_t order_id;
    uint32_t filled_qty;
    uint32_t fill_price;
    uint32_t remaining_qty;
    ExecType type;
    
    bool operator==(const ExecutionReport& other) const {
        return order_id == other.order_id &&
               filled_qty == other.filled_qty &&
               fill_price == other.fill_price &&
               remaining_qty == other.remaining_qty &&
               type == other.type;
    }
    bool operator!=(const ExecutionReport& other) const {
        return !(*this == other);
    }
};

} // namespace hft::core
