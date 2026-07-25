#include <iostream>
#include <cassert>
#include <vector>
#include <hft/utils/publisher.hpp>
#include <hft/utils/replay_server.hpp>
#include <hft/protocol/itch_handler.hpp>

using namespace std;

using namespace hft::core::itch;

void test_EndToEndGapRecovery() {
    cout << "[Publisher] End To End Gap Recovery...\n";
    ReplayServer replay_server;
    
    // Client Setup
    vector<uint64_t> client_processed_sequences;
    ItchGapDetector client_detector(1, [&](const UdpDatagramHeader* h, const uint8_t*, size_t) {
        client_processed_sequences.push_back(get_sequence_number(h));
    });

    // We will simulate a network link that DROPS the second packet
    int packet_counter = 0;
    auto mock_nic = [&](const uint8_t* payload, size_t length) {
        packet_counter++;
        
        // Always log history to Replay Server (simulating the Exchange WAL)
        const UdpDatagramHeader* header = reinterpret_cast<const UdpDatagramHeader*>(payload);
        uint64_t seq = get_sequence_number(header);
        replay_server.inject_history(seq, payload, length);

        if (packet_counter == 2) {
            cout << "[Network] intentionally dropping Packet " << packet_counter << " (Seq: " << seq << ")\n";
            return; // DROP!
        }
        
        // Deliver to client
        client_detector.on_udp_packet_received(payload, length);
    };

    MarketDataPublisher publisher(mock_nic);

    // 1. Publish Msg 1 -> Trigger Flush
    publisher.publish_add_order(100, 5, 'B', 100, 5000);
    publisher.flush(); // Sends Seq 1

    // 2. Publish Msg 2 -> Trigger Flush (This will be DROPPED by our mock NIC)
    publisher.publish_add_order(101, 5, 'S', 50, 5100);
    publisher.flush(); // Sends Seq 2

    // 3. Publish Msg 3 -> Trigger Flush
    publisher.publish_execute_order(100, 100, 999);
    publisher.flush(); // Sends Seq 3

    // Client Verification
    // Client received Seq 1 perfectly.
    // Client received Seq 3, detected gap, buffered it.
    assert(client_processed_sequences.size() == 1); 
    assert(client_processed_sequences[0] == 1);
    assert(client_detector.expected_sequence() == 2);

    // 4. Client Recovery
    // Client queries Gap Fill server for missing Seq 2
    vector<uint8_t> recovered_payload = replay_server.request_gap_fill(2);
    assert(!recovered_payload.empty());

    // Client injects the recovered packet
    client_detector.on_udp_packet_received(recovered_payload.data(), recovered_payload.size());

    // Client should now process Seq 2, and INSTANTLY flush the buffered Seq 3
    assert(client_processed_sequences.size() == 3);
    assert(client_processed_sequences[0] == 1);
    assert(client_processed_sequences[1] == 2);
    assert(client_processed_sequences[2] == 3);
}

void test_MtuBatching() {
    cout << "[Publisher] MTU Batching...\n";
    int transmit_count = 0;
    auto mock_nic = [&](const uint8_t*, size_t) { transmit_count++; };
    MarketDataPublisher publisher(mock_nic);

    // sizeof(AddOrder) is 40 bytes.
    // 1472 max payload - 24 header = 1448 bytes available.
    // 1448 / 40 = 36 messages per datagram.
    
    for (int i = 0; i < 36; i++) {
        publisher.publish_add_order(100, 5, 'B', 100, 5000);
    }
    
    // We added 36 messages, but haven't exceeded 1472 bytes yet.
    assert(transmit_count == 0);

    // The 37th message will push it over the edge and trigger a flush.
    publisher.publish_add_order(101, 5, 'B', 100, 5000);
    assert(transmit_count == 1);
}

int main() {
    test_EndToEndGapRecovery();
    test_MtuBatching();
    cout << "All Publisher tests passed.\n";
    return 0;
}
