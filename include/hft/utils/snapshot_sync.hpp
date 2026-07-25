#pragma once

#include <hft/protocol/itch_format.hpp>
#include <hft/protocol/itch_handler.hpp>
#include <vector>

namespace hft::core::itch {

class SnapshotSynchronizer {
public:
    enum class SyncState {
        WAITING_FOR_SNAPSHOT,
        DOWNLOADING_SNAPSHOT,
        LIVE
    };

    SnapshotSynchronizer(ItchGapDetector& detector) : detector_(detector), state_(SyncState::WAITING_FOR_SNAPSHOT) {}

    // 1. Receive live UDP traffic while downloading the snapshot
    void on_live_udp_packet(const uint8_t* datagram, size_t length) {
        if (state_ == SyncState::LIVE) {
            detector_.on_udp_packet_received(datagram, length);
            return;
        }

        // Buffer UDP packets while we wait for the TCP Snapshot to finish
        buffered_udp_.push_back(std::vector<uint8_t>(datagram, datagram + length));
    }

    // 2. Snapshot completes.
    void on_snapshot_completed(uint64_t snapshot_sequence) {
        state_ = SyncState::LIVE;
        
        // We now have our OrderBook state up to `snapshot_sequence`.
        // We must apply buffered live UDP packets, but ONLY those > snapshot_sequence.
        for (const auto& pkt : buffered_udp_) {
            const UdpDatagramHeader* header = reinterpret_cast<const UdpDatagramHeader*>(pkt.data());
            uint64_t seq = get_sequence_number(header);
            
            // Note: In B-ITCH, seq represents the FIRST message in the datagram.
            // If the datagram overlaps the snapshot, we'd have to parse message by message.
            // For simplicity in this architectural demo, we assume datagram granularity.
            if (seq >= snapshot_sequence) {
                detector_.on_udp_packet_received(pkt.data(), pkt.size());
            }
        }
        buffered_udp_.clear();
    }

private:
    ItchGapDetector& detector_;
    SyncState state_;
    std::vector<std::vector<uint8_t>> buffered_udp_;
};

} // namespace hft::core::itch
