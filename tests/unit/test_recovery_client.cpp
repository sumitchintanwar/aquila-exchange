#include <iostream>
#include <cassert>
#include <hft/storage/recovery_client.hpp>

using namespace std;

using namespace hft::core::recovery;
using namespace hft::core::itch;

struct RecoveryClientTestContext {
    vector<uint64_t> processed_sequences;
    uint64_t requested_gap_start = 0;
    uint64_t requested_gap_end = 0;
    bool snapshot_requested = false;

    vector<uint8_t> build_datagram(uint64_t seq) {
        vector<uint8_t> buffer(sizeof(UdpDatagramHeader) + 10, 0);
        UdpDatagramHeader* h = reinterpret_cast<UdpDatagramHeader*>(buffer.data());
        set_sequence_number(h, seq);
        h->message_count = itch_bswap_16(1);
        return buffer;
    }
};

void test_AutomaticGapDetectionAndHydration() {
    cout << "[Recovery] Automatic Gap Detection And Hydration...\n";
    RecoveryClientTestContext ctx;
    RecoveryClient client(
        [&](const uint8_t* p, size_t) {
            ctx.processed_sequences.push_back(get_sequence_number(reinterpret_cast<const UdpDatagramHeader*>(p)));
        },
        [&](uint64_t start, uint64_t end) {
            ctx.requested_gap_start = start;
            ctx.requested_gap_end = end;
        },
        [&]() { ctx.snapshot_requested = true; }
    );

    // 1. Send Seq 1 (Live)
    auto pkt1 = ctx.build_datagram(1);
    client.on_udp_packet(pkt1.data(), pkt1.size());
    assert(ctx.processed_sequences.size() == 1);
    assert(client.get_expected_sequence() == 2);

    // 2. Network drops Seq 2!
    // 3. Send Seq 3 (Gap Detected)
    auto pkt3 = ctx.build_datagram(3);
    client.on_udp_packet(pkt3.data(), pkt3.size());
    
    // Client should freeze processing (size still 1) and trigger retransmission
    assert(ctx.processed_sequences.size() == 1);
    assert(ctx.requested_gap_start == 2);
    assert(ctx.requested_gap_end == 2);

    // 4. Send Seq 4 (Should be buffered)
    auto pkt4 = ctx.build_datagram(4);
    client.on_udp_packet(pkt4.data(), pkt4.size());
    assert(ctx.processed_sequences.size() == 1);

    // 5. TCP Gap Fill Returns Seq 2
    auto pkt2 = ctx.build_datagram(2);
    client.on_tcp_retransmission_packet(pkt2.data(), pkt2.size());

    // Magic! Seq 2 is processed, which unblocks the buffer, allowing 3 and 4 to drain!
    assert(ctx.processed_sequences.size() == 4);
    assert(ctx.processed_sequences[0] == 1);
    assert(ctx.processed_sequences[1] == 2);
    assert(ctx.processed_sequences[2] == 3);
    assert(ctx.processed_sequences[3] == 4);
    assert(client.get_expected_sequence() == 5);
}

void test_SnapshotBufferDrain() {
    cout << "[Recovery] Snapshot Buffer Drain...\n";
    RecoveryClientTestContext ctx;
    RecoveryClient client(
        [&](const uint8_t* p, size_t) {
            ctx.processed_sequences.push_back(get_sequence_number(reinterpret_cast<const UdpDatagramHeader*>(p)));
        },
        [&](uint64_t, uint64_t) {},
        [&]() { ctx.snapshot_requested = true; }
    );

    // Force Snapshot State by hitting buffer max
    for (int i = 0; i < 10001; ++i) {
        auto pkt = ctx.build_datagram(10 + i);
        client.on_udp_packet(pkt.data(), pkt.size());
    }

    assert(ctx.snapshot_requested);

    // While downloading snapshot, client buffers Live UDP traffic
    auto pkt5001 = ctx.build_datagram(5001); // Stale
    auto pkt5002 = ctx.build_datagram(5002); // Valid
    auto pkt5003 = ctx.build_datagram(5003); // Valid
    
    client.on_udp_packet(pkt5001.data(), pkt5001.size());
    client.on_udp_packet(pkt5002.data(), pkt5002.size());
    client.on_udp_packet(pkt5003.data(), pkt5003.size());

    // Snapshot completes at Sequence 5002
    client.on_snapshot_completed(5002);

    // Engine should discard 5001, and apply 5002 and 5003
    assert(ctx.processed_sequences.size() == 2);
    assert(ctx.processed_sequences[0] == 5002);
    assert(ctx.processed_sequences[1] == 5003);
    assert(client.get_expected_sequence() == 5004);
}

int main() {
    test_AutomaticGapDetectionAndHydration();
    test_SnapshotBufferDrain();
    cout << "All Recovery tests passed.\n";
    return 0;
}
