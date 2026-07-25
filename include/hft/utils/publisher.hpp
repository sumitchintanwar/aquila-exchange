#pragma once

#include <hft/protocol/itch_format.hpp>
#include <vector>
#include <functional>
#include <cstring>

namespace hft::core::itch {

class MarketDataPublisher {
public:
    // Represents pushing the buffer to the NIC DMA Ring
    using HardwareTxCallback = std::function<void(const uint8_t* payload, size_t length)>;

    MarketDataPublisher(HardwareTxCallback tx_cb) : tx_callback_(tx_cb), next_sequence_(1) {
        // Pre-allocate MTU-sized buffer
        tx_buffer_.resize(1500, 0);
        reset_buffer();
    }

    void publish_add_order(uint64_t ref_num, uint32_t symbol_id, char side, uint32_t shares, uint32_t price) {
        AddOrder msg{};
        msg.header.length = itch_bswap_32(sizeof(AddOrder) - sizeof(MessageHeader));
        msg.header.type = 'A';
        set_order_ref_num(&msg, order_ref_num);
        std::memcpy(msg.stock, "AAPL    ", 8); // Example padding
        msg.side = side;
        msg.shares = itch_bswap_32(shares);
        msg.price = itch_bswap_32(price);
        // Timestamp is normally injected here.

        append_to_buffer(reinterpret_cast<const uint8_t*>(&msg), sizeof(AddOrder));
    }

    void publish_execute_order(uint64_t ref_num, uint32_t executed_shares, uint64_t match_num) {
        ExecuteOrder msg{};
        msg.header.length = itch_bswap_32(sizeof(ExecuteOrder) - sizeof(MessageHeader));
        msg.header.type = 'E';
        msg.order_ref_num = itch_bswap_64(ref_num);
        msg.executed_shares = itch_bswap_32(executed_shares);
        msg.match_number = itch_bswap_64(match_num);

        append_to_buffer(reinterpret_cast<const uint8_t*>(&msg), sizeof(ExecuteOrder));
    }

    // Flushes buffer based on micro-timer expiration
    void flush() {
        if (current_message_count_ > 0) {
            commit_and_transmit();
        }
    }

private:
    void append_to_buffer(const uint8_t* msg, size_t len) {
        // Ethernet MTU 1500 - IP(20) - UDP(8) = 1472 max payload
        if (buffer_offset_ + len > 1472) {
            commit_and_transmit();
        }
        
        std::memcpy(tx_buffer_.data() + buffer_offset_, msg, len);
        buffer_offset_ += len;
        current_message_count_++;
    }

    void commit_and_transmit() {
        UdpDatagramHeader* header = reinterpret_cast<UdpDatagramHeader*>(tx_buffer_.data());
        set_sequence_number(header, next_sequence_);
        header->message_count = itch_bswap_32(current_message_count_);
        
        tx_callback_(tx_buffer_.data(), buffer_offset_);
        
        next_sequence_ += current_message_count_;
        reset_buffer();
    }

    void reset_buffer() {
        buffer_offset_ = sizeof(UdpDatagramHeader);
        current_message_count_ = 0;
        
        UdpDatagramHeader* header = reinterpret_cast<UdpDatagramHeader*>(tx_buffer_.data());
        std::strncpy(header->session_string, "2026-07-25", 10);
    }

    std::vector<uint8_t> tx_buffer_;
    size_t buffer_offset_;
    uint16_t current_message_count_;
    uint64_t next_sequence_;
    HardwareTxCallback tx_callback_;
};

} // namespace hft::core::itch
