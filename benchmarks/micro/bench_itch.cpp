#include <benchmark/benchmark.h>
#include <hft/protocol/itch_format.hpp>
#include <vector>
#include <cstring>

using namespace std;

using namespace hft::core::itch;

static void BM_Itch_ExecuteOrder_Serialization(benchmark::State& state) {
    vector<uint8_t> transmission_buffer(1500); // Standard Ethernet MTU
    
    // Header setup
    UdpDatagramHeader header{};
    strncpy(header.session_string, "2026-07-25", 10);
    set_sequence_number(&header, 1);
    
    // Payload setup
    ExecuteOrder exec{};
    exec.header.length = itch_bswap_32(sizeof(ExecuteOrder) - sizeof(MessageHeader));
    exec.header.type = 'E';
    exec.order_ref_num = itch_bswap_64(1000555);
    exec.executed_shares = itch_bswap_32(100);
    exec.match_number = itch_bswap_64(99999);

    for (auto _ : state) {
        // Serialize header
        memcpy(transmission_buffer.data(), &header, sizeof(UdpDatagramHeader));
        
        // Pack 10 executions into one datagram
        size_t offset = sizeof(UdpDatagramHeader);
        for (int i = 0; i < 10; ++i) {
            memcpy(transmission_buffer.data() + offset, &exec, sizeof(ExecuteOrder));
            offset += sizeof(ExecuteOrder);
        }
        
        benchmark::DoNotOptimize(transmission_buffer);
    }
}

BENCHMARK(BM_Itch_ExecuteOrder_Serialization);
BENCHMARK_MAIN();
