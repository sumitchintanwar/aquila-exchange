#pragma once

#include <hft/protocol/itch_format.hpp>
#include <map>
#include <vector>
#include <functional>
#include <iostream>

namespace hft::core::itch {

class ItchGapDetector {
public:
    using OnDatagramCallback = std::function<void(const UdpDatagramHeader*, const uint8_t*, size_t)>;

    ItchGapDetector(uint64_t initial_expected_seq, OnDatagramCallback cb) 
        : expected_seq_(initial_expected_seq), on_datagram_(cb) {}

    // Simulates receiving a UDP datagram from the NIC
    void on_udp_packet_received(const uint8_t* datagram, size_t length) {
        if (length < sizeof(UdpDatagramHeader)) return;

        const UdpDatagramHeader* header = reinterpret_cast<const UdpDatagramHeader*>(datagram);
        uint64_t seq = get_sequence_number(header);

        if (seq == expected_seq_) {
            // Perfect arrival. Dispatch and check for buffered packets.
            dispatch_and_flush(seq, datagram, length);
        } else if (seq > expected_seq_) {
            // Gap detected! Buffer it.
            std::cout << "[B-ITCH] Gap Detected. Expected: " << expected_seq_ << " Got: " << seq << ". Buffering.\n";
            buffer_[seq] = std::vector<uint8_t>(datagram, datagram + length);
        } else {
            // Duplicate (Seq < expected). Already processed. Drop it safely.
        }
    }

    uint64_t expected_sequence() const { return expected_seq_; }

private:
    void dispatch_and_flush(uint64_t seq, const uint8_t* datagram, size_t length) {
        // Dispatch the current packet
        const UdpDatagramHeader* header = reinterpret_cast<const UdpDatagramHeader*>(datagram);
        const uint8_t* payload = datagram + sizeof(UdpDatagramHeader);
        size_t payload_length = length - sizeof(UdpDatagramHeader);
        
        on_datagram_(header, payload, payload_length);
        expected_seq_ = seq + 1; // Assuming 1 sequence integer per datagram for simplicity

        // Recursively flush any buffered packets that are now unblocked
        auto it = buffer_.find(expected_seq_);
        while (it != buffer_.end()) {
            std::cout << "[B-ITCH] Recovered buffered sequence: " << expected_seq_ << "\n";
            const uint8_t* buff_datagram = it->second.data();
            size_t buff_length = it->second.size();
            
            const UdpDatagramHeader* buff_header = reinterpret_cast<const UdpDatagramHeader*>(buff_datagram);
            const uint8_t* buff_payload = buff_datagram + sizeof(UdpDatagramHeader);
            size_t buff_payload_length = buff_length - sizeof(UdpDatagramHeader);
            
            on_datagram_(buff_header, buff_payload, buff_payload_length);
            
            expected_seq_++;
            buffer_.erase(it);
            it = buffer_.find(expected_seq_);
        }
    }

    uint64_t expected_seq_;
    std::map<uint64_t, std::vector<uint8_t>> buffer_;
    OnDatagramCallback on_datagram_;
};

} // namespace hft::core::itch
