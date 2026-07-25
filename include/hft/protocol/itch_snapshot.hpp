#pragma once

#include <hft/protocol/itch_format.hpp>
#include <vector>

namespace hft::core::itch {

// A mock struct representing an internal OrderBook entry
struct MockOrder {
    uint64_t order_ref_num;
    uint32_t symbol_id;
    char side;
    uint32_t shares;
    uint32_t price;
};

class ItchSnapshotGenerator {
public:
    // Generates a massive TCP payload of 'AddOrder' messages representing the live book state.
    // Returns the sequence number at which the snapshot is valid.
    static std::pair<uint64_t, std::vector<uint8_t>> generate_snapshot(const std::vector<MockOrder>& live_book, uint64_t current_seq) {
        std::vector<uint8_t> payload;
        
        for (const auto& order : live_book) {
            AddOrder msg{};
            msg.header.length = itch_bswap_32(sizeof(AddOrder) - sizeof(MessageHeader));
            msg.header.type = 'A';
            
            set_order_ref_num(&msg, order.order_id);
            std::memcpy(msg.stock, "AAPL    ", 8);
            msg.side = (side == Side::BUY) ? 'B' : 'S';
            msg.shares = itch_bswap_32(order.qty);
            msg.price = itch_bswap_32(order.price);
            
            const uint8_t* raw = reinterpret_cast<const uint8_t*>(&msg);
            payload.insert(payload.end(), raw, raw + sizeof(AddOrder));
        }

        return {current_seq, payload};
    }
};

} // namespace hft::core::itch
