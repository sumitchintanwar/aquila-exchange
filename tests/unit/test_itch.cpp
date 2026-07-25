#include <iostream>
#include <cassert>
#include <cstddef>
#include <vector>
#include <hft/protocol/itch_format.hpp>
#include <hft/protocol/itch_handler.hpp>

using namespace std;

using namespace hft::core::itch;

void test_StructAlignmentProof() {
    cout << "[ITCH Protocol] Struct Alignment Proof...\n";
    // Mathematical proof that our manual padding works perfectly
    
    // UdpDatagramHeader offset proof
    assert(offsetof(UdpDatagramHeader, sequence_number) == 16); // 8-byte aligned!
    assert(offsetof(UdpDatagramHeader, message_count) == 24);   // 2-byte aligned
    
    // AddOrder offset proof
    assert(offsetof(AddOrder, order_ref_num) == 13);
    assert(offsetof(AddOrder, side) == 21);
    assert(offsetof(AddOrder, shares) == 22);
    assert(offsetof(AddOrder, stock) == 26);
    assert(offsetof(AddOrder, price) == 34);

    // ExecuteOrder offset proof
    assert(offsetof(ExecuteOrder, order_ref_num) == 13);
    assert(offsetof(ExecuteOrder, executed_shares) == 21);
    assert(offsetof(ExecuteOrder, match_number) == 25);
}

void test_OutOfOrderPacketRecovery() {
    cout << "[ITCH Protocol] Out of Order Packet Recovery...\n";
    vector<uint64_t> processed_sequences;
    ItchGapDetector detector(100, [&](const UdpDatagramHeader* h, const uint8_t*, size_t) {
        processed_sequences.push_back(get_sequence_number(h));
    });

    // Generate 3 UDP packets
    UdpDatagramHeader p100{}; set_sequence_number(&p100, 100);
    UdpDatagramHeader p101{}; set_sequence_number(&p101, 101);
    UdpDatagramHeader p102{}; set_sequence_number(&p102, 102);

    // Scenario: Packet 101 is dropped by the physical network switch. Packet 102 arrives early.
    detector.on_udp_packet_received(reinterpret_cast<const uint8_t*>(&p100), sizeof(p100));
    detector.on_udp_packet_received(reinterpret_cast<const uint8_t*>(&p102), sizeof(p102)); // Gap!

    // Only 100 should be processed. 102 is safely buffered.
    assert(processed_sequences.size() == 1);
    assert(processed_sequences[0] == 100);
    assert(detector.expected_sequence() == 101);

    // Later, the client queries the Gap Fill Server and injects Packet 101
    detector.on_udp_packet_received(reinterpret_cast<const uint8_t*>(&p101), sizeof(p101));

    // The detector processes 101, then instantly flushes the buffered 102.
    assert(processed_sequences.size() == 3);
    assert(processed_sequences[0] == 100);
    assert(processed_sequences[1] == 101);
    assert(processed_sequences[2] == 102);
    assert(detector.expected_sequence() == 103);
}

int main() {
    test_StructAlignmentProof();
    test_OutOfOrderPacketRecovery();
    cout << "All ITCH tests passed.\n";
    return 0;
}
