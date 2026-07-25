#include <benchmark/benchmark.h>
#include <hft/net/soupbintcp_session.hpp>

using namespace std;

using namespace hft::core::soupbintcp;

static void BM_SoupBinTCP_Ingest_Throughput(benchmark::State& state) {
    SoupBinTCPSession session;
    session.set_callbacks(
        [](const LoginRequestPacket*) { return true; },
        [](const uint8_t*, size_t) { benchmark::DoNotOptimize(1); },
        []() {}
    );

    // Mock Login
    LoginRequestPacket login{};
    set_packet_length(&login.header, sizeof(LoginRequestPacket) - 2);
    login.header.type = 'L';
    session.feed_bytes(reinterpret_cast<const uint8_t*>(&login), sizeof(login));

    // Prepare 64-byte Payload Frame
    UnsequencedDataPacket pkt{};
    set_packet_length(&pkt.header, 1 + 64);
    pkt.header.type = 'U';
    
    vector<uint8_t> frame(sizeof(pkt) + 64, 0);
    memcpy(frame.data(), &pkt, sizeof(pkt));

    for (auto _ : state) {
        // Feed an entire frame. Measures exactly how fast we can pull the length, 
        // identify boundaries, and dispatch the callback.
        session.feed_bytes(frame.data(), frame.size());
    }
    
    state.SetBytesProcessed(state.iterations() * frame.size());
    state.SetItemsProcessed(state.iterations());
}

BENCHMARK(BM_SoupBinTCP_Ingest_Throughput);
BENCHMARK_MAIN();
