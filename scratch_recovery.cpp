#include <iostream>
#include <chrono>
#include <vector>
#include "recovery_client.hpp"

using namespace std;

using namespace hft::core::recovery;
using namespace hft::core::itch;

int main() {
    RecoveryClient client(
        [&](const uint8_t*, size_t) {},
        [&](uint64_t, uint64_t) {},
        [&]() {}
    );

    vector<uint8_t> buffer_live(sizeof(UdpDatagramHeader) + 10, 0);
    UdpDatagramHeader* h1 = reinterpret_cast<UdpDatagramHeader*>(buffer_live.data());
    h1->message_count = itch_bswap_32(1);

    vector<uint8_t> buffer_tcp(sizeof(UdpDatagramHeader) + 10, 0);
    UdpDatagramHeader* h2 = reinterpret_cast<UdpDatagramHeader*>(buffer_tcp.data());
    h2->message_count = itch_bswap_32(1);

    uint64_t seq = 1;
    
    cout << "[BENCH] Timing Recovery Client Gap-Fill Pipeline...\n";
    auto start = chrono::high_resolution_clock::now();
    
    for (int i = 0; i < 500000; i++) {
        // Send Live Sequence N
        set_sequence_number(h1, seq);
        client.on_udp_packet(buffer_live.data(), buffer_live.size());

        // Drop Sequence N+1. Send Sequence N+2 (Triggers Gap Fill state transition)
        set_sequence_number(h1, seq + 2);
        client.on_udp_packet(buffer_live.data(), buffer_live.size());

        // Apply TCP Gap Fill (Sequence N+1)
        set_sequence_number(h2, seq + 1);
        client.on_tcp_retransmission_packet(buffer_tcp.data(), buffer_tcp.size());
        
        seq += 3;
    }
    
    auto end = chrono::high_resolution_clock::now();
    auto diff = chrono::duration_cast<chrono::microseconds>(end - start).count();
    
    cout << "[BENCH] Gap-Fill Processing Latency: " << (diff * 1000.0) / 1500000.0 << " nanoseconds per packet\n";
    cout << "[BENCH] Recovery Throughput: " << (1500000.0 / (diff / 1000000.0)) / 1000000.0 << " M_Ops/sec\n";
    
    return 0;
}
