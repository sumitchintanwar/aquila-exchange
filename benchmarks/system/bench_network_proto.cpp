// benchmarks/system/bench_network_proto.cpp
//
// Level 2 — Network Protocol Benchmark
//
// Measures serialization and deserialization performance for all three
// protocol layers with full tail statistics (p50–p99.99):
//
//   1. SoupBinTCP frame parsing (per-message dispatch)
//   2. OUCH serialization   — building an EnterOrder binary packet
//   3. OUCH deserialization — reading price/quantity/side from raw bytes
//   4. ITCH serialization   — building an AddOrder binary message
//   5. ITCH deserialization — reading fields from a raw ITCH message
//   6. Batch size scaling   — 1, 10, 100, 1 000 messages per batch

#include "../../benchmarks/framework/latency_stats.hpp"
#include <hft/protocol/ouch_format.hpp>
#include <hft/protocol/itch_format.hpp>
#include <hft/net/soupbintcp_session.hpp>
#include <hft/net/soupbintcp_format.hpp>

#include <cstring>
#include <iomanip>
#include <iostream>
#include <vector>

using namespace hft::core;
using namespace hft::core::ouch;
using namespace hft::core::soupbintcp;
using namespace hft::bench;

// ─────────────────────────────────────────────────────────────────────────────
// 1. SoupBinTCP frame parsing
// ─────────────────────────────────────────────────────────────────────────────
static void bench_soupbintcp_parse() {
    constexpr size_t N = 1'000'000;

    SoupBinTCPSession session;
    size_t dispatched = 0;
    session.set_callbacks(
        [](const LoginRequestPacket*) { return 0; },
        [&](const uint8_t*, size_t) { ++dispatched; },
        []() {}
    );

    // Mock login
    LoginRequestPacket login{};
    set_packet_length(&login.header, sizeof(LoginRequestPacket) - 2);
    login.header.type = 'L';
    session.feed_bytes(reinterpret_cast<const uint8_t*>(&login), sizeof(login));

    // Prepare a 64-byte payload frame
    UnsequencedDataPacket pkt{};
    set_packet_length(&pkt.header, 1 + 64);
    pkt.header.type = 'U';
    std::vector<uint8_t> frame(sizeof(pkt) + 64, 0x42);
    std::memcpy(frame.data(), &pkt, sizeof(pkt));

    LatencyStats stats(N);
    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns();
        session.feed_bytes(frame.data(), frame.size());
        stats.record(now_ns() - t0);
    }
    stats.print_report("SoupBinTCP Frame Parse (64-byte payload)");
}

// ─────────────────────────────────────────────────────────────────────────────
// 2. OUCH serialization (build EnterOrder packet)
// ─────────────────────────────────────────────────────────────────────────────
static void bench_ouch_serialize() {
    constexpr size_t N = 2'000'000;
    EnterOrder pkt{};
    LatencyStats stats(N);

    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns();
        std::memset(&pkt, 0, sizeof(pkt));
        set_price(&pkt, 500'000 + static_cast<uint32_t>(i % 1000));
        set_shares(&pkt, 100);
        pkt.side = 'B';
        std::memcpy(pkt.token, "TOK_BENCH     ", 14);
        asm volatile("" : : "g"(pkt) : "memory");
        stats.record(now_ns() - t0);
    }
    stats.print_report("OUCH EnterOrder Serialization");
}

// ─────────────────────────────────────────────────────────────────────────────
// 3. OUCH deserialization (extract fields from raw packet)
// ─────────────────────────────────────────────────────────────────────────────
static void bench_ouch_deserialize() {
    constexpr size_t N = 2'000'000;

    EnterOrder pkt{};
    set_price(&pkt, 500'000);
    set_shares(&pkt, 100);
    pkt.side = 'B';

    volatile uint32_t sink_price = 0, sink_qty = 0;
    volatile char     sink_side  = 0;
    LatencyStats stats(N);

    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns();
        sink_price = get_price(&pkt);
        sink_qty   = get_shares(&pkt);
        sink_side  = pkt.side;
        asm volatile("" : : "g"(sink_price), "g"(sink_qty), "g"(sink_side) : "memory");
        stats.record(now_ns() - t0);
    }
    (void)sink_price; (void)sink_qty; (void)sink_side;
    stats.print_report("OUCH EnterOrder Deserialization");
}

// ─────────────────────────────────────────────────────────────────────────────
// 4. ITCH serialization stub
//    (Builds a 40-byte ITCH-style add-order message into a buffer)
// ─────────────────────────────────────────────────────────────────────────────
static void bench_itch_serialize() {
    constexpr size_t N = 2'000'000;
    alignas(64) uint8_t buf[64]{};
    LatencyStats stats(N);

    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns();
        buf[0] = 'A';                   // type
        uint64_t seq = i + 1;
        uint32_t price = 500'000;
        uint32_t qty   = 100;
        std::memcpy(buf + 1,  &seq,   8);
        std::memcpy(buf + 9,  &price, 4);
        std::memcpy(buf + 13, &qty,   4);
        asm volatile("" : : "r"(buf) : "memory");
        stats.record(now_ns() - t0);
    }
    (void)buf;
    stats.print_report("ITCH AddOrder Serialization (stub)");
}

// ─────────────────────────────────────────────────────────────────────────────
// 5. ITCH deserialization stub (read fields from pre-built message)
// ─────────────────────────────────────────────────────────────────────────────
static void bench_itch_deserialize() {
    constexpr size_t N = 2'000'000;
    alignas(64) uint8_t buf[64]{};
    buf[0] = 'A';
    uint64_t seq = 999; uint32_t price = 500'000; uint32_t qty = 100;
    std::memcpy(buf + 1, &seq, 8); std::memcpy(buf + 9, &price, 4);
    std::memcpy(buf + 13, &qty, 4);

    volatile uint64_t s_seq; volatile uint32_t s_price, s_qty;
    LatencyStats stats(N);

    for (size_t i = 0; i < N; ++i) {
        uint64_t t0 = now_ns();
        std::memcpy(const_cast<uint64_t*>(&s_seq),   buf + 1,  8);
        std::memcpy(const_cast<uint32_t*>(&s_price), buf + 9,  4);
        std::memcpy(const_cast<uint32_t*>(&s_qty),   buf + 13, 4);
        asm volatile("" : : "g"(s_seq), "g"(s_price), "g"(s_qty) : "memory");
        stats.record(now_ns() - t0);
    }
    (void)s_seq; (void)s_price; (void)s_qty;
    stats.print_report("ITCH AddOrder Deserialization (stub)");
}

// ─────────────────────────────────────────────────────────────────────────────
// 6. Batch size scaling
// ─────────────────────────────────────────────────────────────────────────────
static void bench_batch_scaling() {
    std::cout << "\n=== Batch Size Scaling (OUCH serialize + SoupBinTCP frame) ===\n";
    std::cout << std::left
              << std::setw(14) << "Batch size"
              << std::setw(16) << "p50 ns/batch"
              << std::setw(16) << "p99 ns/batch"
              << std::setw(16) << "ns/msg (p50)"
              << "throughput\n";
    std::cout << std::string(70, '-') << "\n";

    SoupBinTCPSession session;
    session.set_callbacks(
        [](const LoginRequestPacket*) { return 0; },
        [](const uint8_t*, size_t) {},
        []() {}
    );
    LoginRequestPacket login{};
    set_packet_length(&login.header, sizeof(LoginRequestPacket) - 2);
    login.header.type = 'L';
    session.feed_bytes(reinterpret_cast<const uint8_t*>(&login), sizeof(login));

    for (size_t batch : {1UL, 10UL, 100UL, 1'000UL}) {
        constexpr size_t REPS = 50'000;
        std::vector<uint8_t> frame_buf;
        frame_buf.resize(batch * (sizeof(UnsequencedDataPacket) + sizeof(EnterOrder)));

        LatencyStats stats(REPS);
        for (size_t r = 0; r < REPS; ++r) {
            uint64_t t0 = now_ns();
            // Build batch of OUCH packets inside SoupBinTCP frames
            size_t offset = 0;
            for (size_t j = 0; j < batch; ++j) {
                UnsequencedDataPacket hdr{};
                set_packet_length(&hdr.header, 1 + sizeof(EnterOrder));
                hdr.header.type = 'U';
                std::memcpy(frame_buf.data() + offset, &hdr, sizeof(hdr));
                offset += sizeof(hdr);

                EnterOrder order{};
                set_price(&order, 500'000 + static_cast<uint32_t>(j));
                set_shares(&order, 100);
                order.side = 'B';
                std::memcpy(frame_buf.data() + offset, &order, sizeof(order));
                offset += sizeof(order);
            }
            asm volatile("" : : "r"(frame_buf.data()) : "memory");
            stats.record(now_ns() - t0);
        }

        auto rpt = stats.compute();
        double ns_per_msg = rpt.p50_ns / static_cast<double>(batch);
        double tput_mops  = 1e9 / rpt.p50_ns * static_cast<double>(batch) / 1e6;
        std::cout << std::setw(14) << batch
                  << std::fixed << std::setprecision(1)
                  << std::setw(16) << rpt.p50_ns
                  << std::setw(16) << rpt.p99_ns
                  << std::setw(16) << ns_per_msg
                  << std::setprecision(2) << tput_mops << " M/s\n";
    }
}

int main() {
    std::cout << "╔══════════════════════════════════════════════════════╗\n";
    std::cout << "║  Aquila Exchange — Level 2 Network Protocol Bench    ║\n";
    std::cout << "╚══════════════════════════════════════════════════════╝\n";

    bench_soupbintcp_parse();
    bench_ouch_serialize();
    bench_ouch_deserialize();
    bench_itch_serialize();
    bench_itch_deserialize();
    bench_batch_scaling();

    return 0;
}
