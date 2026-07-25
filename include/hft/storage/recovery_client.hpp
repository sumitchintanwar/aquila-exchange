#pragma once

#include <hft/protocol/itch_format.hpp>
#include <vector>
#include <functional>
#include <iostream>
#include <algorithm>
#include <cstring>

namespace hft::core::recovery {

enum class RecoveryState {
    LIVE,
    RECOVERING_GAP,
    RECOVERING_SNAPSHOT
};

struct BufferedUdpPacket {
    size_t length;
    uint8_t data[1500]; // Max MTU
};

class RecoveryClient {
public:
    using MessageCallback = std::function<void(const uint8_t* payload, size_t length)>;
    using RetransmissionRequestCallback = std::function<void(uint64_t start_seq, uint64_t end_seq)>;
    using SnapshotRequestCallback = std::function<void()>;

    // Maximum UDP packets to buffer during a TCP gap fill before aborting to Snapshot
    static constexpr size_t MAX_UDP_BUFFER_SIZE = 10000;

    RecoveryClient(MessageCallback msg_cb, 
                   RetransmissionRequestCallback retrans_cb, 
                   SnapshotRequestCallback snapshot_cb) 
        : on_message_(msg_cb), 
          on_retransmission_req_(retrans_cb), 
          on_snapshot_req_(snapshot_cb),
          state_(RecoveryState::LIVE),
          expected_sequence_(1),
          udp_buffer_count_(0) {
          
        udp_buffer_.resize(MAX_UDP_BUFFER_SIZE);
    }

    // Hot-Path UDP Ingestion
    void on_udp_packet(const uint8_t* datagram, size_t length) {
        const itch::UdpDatagramHeader* header = reinterpret_cast<const itch::UdpDatagramHeader*>(datagram);
        uint64_t inbound_seq = itch::get_sequence_number(header);
        uint16_t msg_count = itch_bswap_16(header->message_count);

        if (state_ == RecoveryState::LIVE) {
            if (inbound_seq == expected_sequence_) {
                // Perfect hit!
                process_payload(datagram, length);
                expected_sequence_ += msg_count;
            } else if (inbound_seq < expected_sequence_) {
                // Duplicate packet from B-Feed. Drop it (O(1) latency)
                return;
            } else {
                // GAP DETECTED!
                std::cout << "[RecoveryClient] Gap detected. Expected: " << expected_sequence_ 
                          << " Received: " << inbound_seq << "\n";
                state_ = RecoveryState::RECOVERING_GAP;
                buffer_packet(datagram, length);
                on_retransmission_req_(expected_sequence_, inbound_seq - 1);
            }
        } else {
            // We are already recovering. Buffer the live traffic.
            buffer_packet(datagram, length);
        }
    }

    // Called when the TCP Gap Fill returns a historical packet
    void on_tcp_retransmission_packet(const uint8_t* datagram, size_t length) {
        if (state_ != RecoveryState::RECOVERING_GAP) return;

        const itch::UdpDatagramHeader* header = reinterpret_cast<const itch::UdpDatagramHeader*>(datagram);
        uint64_t inbound_seq = itch::get_sequence_number(header);
        uint16_t msg_count = itch_bswap_16(header->message_count);

        if (inbound_seq == expected_sequence_) {
            process_payload(datagram, length);
            expected_sequence_ += msg_count;
        }

        // Check if the gap is closed
        try_drain_buffer();
    }

    // Called when the massive TCP Snapshot finishes downloading
    void on_snapshot_completed(uint64_t snapshot_sequence) {
        if (state_ != RecoveryState::RECOVERING_SNAPSHOT) return;

        expected_sequence_ = snapshot_sequence;
        
        // Scan the UDP buffer. Discard stale packets, keep valid ones.
        std::vector<BufferedUdpPacket> valid_packets;
        
        for (size_t i = 0; i < udp_buffer_count_; ++i) {
            const itch::UdpDatagramHeader* header = reinterpret_cast<const itch::UdpDatagramHeader*>(udp_buffer_[i].data);
            uint64_t seq = itch::get_sequence_number(header);
            if (seq >= snapshot_sequence) {
                valid_packets.push_back(udp_buffer_[i]);
            }
        }

        udp_buffer_count_ = 0;
        state_ = RecoveryState::LIVE;

        // Replay valid overlapping UDP packets
        for (const auto& pkt : valid_packets) {
            on_udp_packet(pkt.data, pkt.length);
        }
    }

    uint64_t get_expected_sequence() const { return expected_sequence_; }

private:
    void process_payload(const uint8_t* datagram, size_t length) {
        on_message_(datagram, length);
    }

    void buffer_packet(const uint8_t* datagram, size_t length) {
        if (udp_buffer_count_ >= MAX_UDP_BUFFER_SIZE) {
            std::cout << "[RecoveryClient] FATAL: UDP Buffer Overflow. Escalating to Snapshot Recovery.\n";
            udp_buffer_count_ = 0;
            state_ = RecoveryState::RECOVERING_SNAPSHOT;
            on_snapshot_req_();
            return;
        }
        BufferedUdpPacket& pkt = udp_buffer_[udp_buffer_count_++];
        pkt.length = std::min<size_t>(length, 1500);
        std::memcpy(pkt.data, datagram, pkt.length);
    }

    void try_drain_buffer() {
        // Sort buffer by sequence just in case
        std::sort(udp_buffer_.begin(), udp_buffer_.begin() + udp_buffer_count_, [](const BufferedUdpPacket& a, const BufferedUdpPacket& b) {
            return itch::get_sequence_number(reinterpret_cast<const itch::UdpDatagramHeader*>(a.data)) < 
                   itch::get_sequence_number(reinterpret_cast<const itch::UdpDatagramHeader*>(b.data));
        });

        size_t write_idx = 0;
        bool closed_gap = false;
        
        for (size_t i = 0; i < udp_buffer_count_; ++i) {
            const itch::UdpDatagramHeader* header = reinterpret_cast<const itch::UdpDatagramHeader*>(udp_buffer_[i].data);
            uint64_t seq = itch::get_sequence_number(header);
            uint16_t msg_count = itch_bswap_16(header->message_count);

            if (seq == expected_sequence_) {
                process_payload(udp_buffer_[i].data, udp_buffer_[i].length);
                expected_sequence_ += msg_count;
                // Packet processed, don't keep it
            } else if (seq < expected_sequence_) {
                // Stale/Duplicate, don't keep it
            } else {
                // Still missing a gap, keep it
                if (write_idx != i) {
                    udp_buffer_[write_idx] = udp_buffer_[i];
                }
                write_idx++;
            }
        }
        
        udp_buffer_count_ = write_idx;

        if (udp_buffer_count_ == 0) {
            std::cout << "[RecoveryClient] Gap closed. Resuming LIVE processing.\n";
            state_ = RecoveryState::LIVE;
        }
    }

    MessageCallback on_message_;
    RetransmissionRequestCallback on_retransmission_req_;
    SnapshotRequestCallback on_snapshot_req_;
    
    RecoveryState state_;
    uint64_t expected_sequence_;
    std::vector<BufferedUdpPacket> udp_buffer_;
    size_t udp_buffer_count_;
};

} // namespace hft::core::recovery
