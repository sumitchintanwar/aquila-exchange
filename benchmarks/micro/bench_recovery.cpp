#include <benchmark/benchmark.h>
#include <hft/storage/recovery_client.hpp>

using namespace std;

using namespace hft::core::recovery;
using namespace hft::core::itch;

static void BM_RecoveryClient_ApplyGapFill(benchmark::State& state) {
    RecoveryClient client(
        [&](const uint8_t*, size_t) {},
        [&](uint64_t, uint64_t) {},
        [&]() {}
    );

    // Setup Datagrams
    vector<uint8_t> buffer_live(sizeof(UdpDatagramHeader) + 10, 0);
    UdpDatagramHeader* h1 = reinterpret_cast<UdpDatagramHeader*>(buffer_live.data());
    h1->message_count = itch_bswap_32(1);

    vector<uint8_t> buffer_tcp(sizeof(UdpDatagramHeader) + 10, 0);
    UdpDatagramHeader* h2 = reinterpret_cast<UdpDatagramHeader*>(buffer_tcp.data());
    h2->message_count = itch_bswap_32(1);

    uint64_t seq = 1;

    for (auto _ : state) {
        // Send Live Sequence 1
        set_sequence_number(h1, seq);
        client.on_udp_packet(buffer_live.data(), buffer_live.size());

        // Drop Sequence 2. Send Sequence 3 (Triggers Gap Fill)
        set_sequence_number(h1, seq + 2);
        client.on_udp_packet(buffer_live.data(), buffer_live.size());

        // Apply TCP Gap Fill (Sequence 2)
        set_sequence_number(h2, seq + 1);
        client.on_tcp_retransmission_packet(buffer_tcp.data(), buffer_tcp.size());
        
        seq += 3;
    }
    
    state.SetItemsProcessed(state.iterations());
}

BENCHMARK(BM_RecoveryClient_ApplyGapFill);
BENCHMARK_MAIN();
