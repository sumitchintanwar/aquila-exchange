#include <hft/net/tcp_framer.hpp>
#include <iostream>
#include <vector>
#include <cassert>
#include <cstring>
#include <random>
#include <chrono>

using namespace std;

using namespace hft::core;

#pragma pack(push, 1)
struct MyHeader {
    uint16_t length;
    uint8_t  msg_type;
    uint16_t get_length() const { return length; }
};
#pragma pack(pop)

void test_unit_coalescing() {
    cout << "[Unit Test] Coalescing & Fragmentation\n";
    
    int msgs_received = 0;
    auto handler = [&](const MyHeader& hdr, const uint8_t* payload) {
        msgs_received++;
        assert(hdr.length == 10);
        assert(hdr.msg_type == 0x42);
        assert(payload[0] == 0xAA);
        assert(payload[6] == 0xBB);
    };

    TCPFramer<MyHeader> framer(1024, handler);

    // Build a message
    vector<uint8_t> raw_msg(10, 0);
    MyHeader hdr{10, 0x42};
    memcpy(raw_msg.data(), &hdr, sizeof(MyHeader));
    raw_msg[sizeof(MyHeader)] = 0xAA;
    raw_msg[9] = 0xBB;

    // 1. Partial insert
    framer.ingest(raw_msg.data(), 2);
    assert(msgs_received == 0);
    framer.ingest(raw_msg.data() + 2, 8);
    assert(msgs_received == 1);

    // 2. Coalesced insert (3 messages at once)
    vector<uint8_t> coalesced;
    coalesced.insert(coalesced.end(), raw_msg.begin(), raw_msg.end());
    coalesced.insert(coalesced.end(), raw_msg.begin(), raw_msg.end());
    coalesced.insert(coalesced.end(), raw_msg.begin(), raw_msg.end());
    framer.ingest(coalesced.data(), coalesced.size());
    assert(msgs_received == 4);

    // 3. Wraparound test
    // To force wraparound, capacity is 100. We push 9 messages (90 bytes).
    TCPFramer<MyHeader> wrap_framer(100, handler); 
    msgs_received = 0; 
    
    for (int i=0; i<9; i++) {
        wrap_framer.ingest(raw_msg.data(), 10);
    }
    assert(msgs_received == 9);
    
    // Push one message byte by byte to force the wraparound at byte 100.
    for(int i=0; i<10; i++) {
        wrap_framer.ingest(raw_msg.data() + i, 1);
    }
    assert(msgs_received == 10);

    cout << "  -> Passed\n";
}

void test_fuzz_incremental() {
    cout << "[Fuzz Test] Random Byte Ingestion\n";
    
    int msgs_received = 0;
    auto handler = [&](const MyHeader& hdr, const uint8_t* payload) {
        msgs_received++;
    };

    TCPFramer<MyHeader> framer(2048, handler);

    // Build 1000 consecutive messages
    vector<uint8_t> stream;
    for (int i = 0; i < 1000; ++i) {
        MyHeader hdr{20, 0x99}; // 20 bytes total
        uint8_t msg[20] = {0};
        memcpy(msg, &hdr, sizeof(MyHeader));
        stream.insert(stream.end(), msg, msg + 20);
    }

    mt19937 gen(1337);
    uniform_int_distribution<size_t> chunk_dist(1, 33); // Random chunk size

    size_t ingested = 0;
    while (ingested < stream.size()) {
        size_t chunk = chunk_dist(gen);
        chunk = min(chunk, stream.size() - ingested);
        
        framer.ingest(stream.data() + ingested, chunk);
        ingested += chunk;
    }

    assert(msgs_received == 1000);
    cout << "  -> Passed\n";
}

void test_stress() {
    cout << "[Stress Test] 10,000,000 Messages\n";
    
    uint64_t msgs_received = 0;
    auto handler = [&](const MyHeader& hdr, const uint8_t* payload) {
        msgs_received++;
    };

    TCPFramer<MyHeader> framer(8192, handler);

    vector<uint8_t> msg(64, 0);
    MyHeader hdr{64, 0x01};
    memcpy(msg.data(), &hdr, sizeof(MyHeader));

    auto start = chrono::high_resolution_clock::now();
    for (int i = 0; i < 10'000'000; ++i) {
        framer.ingest(msg.data(), 64);
    }
    auto end = chrono::high_resolution_clock::now();
    
    assert(msgs_received == 10'000'000);
    
    double duration = chrono::duration<double, milli>(end - start).count();
    cout << "  Processed 10M messages in " << duration << " ms\n";
    cout << "  -> Passed\n";
}

int main() {
    test_unit_coalescing();
    test_fuzz_incremental();
    test_stress();
    return 0;
}
