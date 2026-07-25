#include <benchmark/benchmark.h>
#include <hft/protocol/simd_parser.hpp>
#include <vector>
#include <string>

using namespace std;

using namespace hft::core;

constexpr size_t PACKET_SIZE = 1024;
constexpr uint8_t DELIMITER = 0x01; // SOH byte (FIX Protocol)

// Create a large ASCII buffer with the delimiter at the very end
static vector<uint8_t> CreateNetworkPacket() {
    vector<uint8_t> packet(PACKET_SIZE, 'A'); 
    packet[PACKET_SIZE - 1] = DELIMITER;
    return packet;
}

static void BM_Scalar_Scan(benchmark::State& state) {
    auto packet = CreateNetworkPacket();

    for (auto _ : state) {
        int64_t index = simd::find_delimiter_scalar(packet.data(), packet.size(), DELIMITER);
        benchmark::DoNotOptimize(index);
    }
    
    state.SetBytesProcessed(int64_t(state.iterations()) * int64_t(PACKET_SIZE));
}
BENCHMARK(BM_Scalar_Scan)->Unit(benchmark::kNanosecond);

static void BM_AVX2_Scan(benchmark::State& state) {
    if (!simd::cpu_supports_avx2()) {
        state.SkipWithError("CPU does not support AVX2. Cannot run benchmark.");
        return;
    }

    auto packet = CreateNetworkPacket();

    for (auto _ : state) {
#if defined(__AVX2__) || defined(_MSC_VER)
        int64_t index = simd::find_delimiter_avx2(packet.data(), packet.size(), DELIMITER);
        benchmark::DoNotOptimize(index);
#endif
    }
    
    state.SetBytesProcessed(int64_t(state.iterations()) * int64_t(PACKET_SIZE));
}
BENCHMARK(BM_AVX2_Scan)->Unit(benchmark::kNanosecond);

static void BM_Dynamic_Dispatch_Scan(benchmark::State& state) {
    auto packet = CreateNetworkPacket();

    for (auto _ : state) {
        // Tests the overhead of the static boolean check vs native speed
        int64_t index = simd::find_delimiter(packet.data(), packet.size(), DELIMITER);
        benchmark::DoNotOptimize(index);
    }
    
    state.SetBytesProcessed(int64_t(state.iterations()) * int64_t(PACKET_SIZE));
}
BENCHMARK(BM_Dynamic_Dispatch_Scan)->Unit(benchmark::kNanosecond);

BENCHMARK_MAIN();
