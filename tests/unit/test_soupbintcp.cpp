#include <iostream>
#include <cassert>
#include <vector>
#include <cstring>
#include <hft/net/soupbintcp_session.hpp>

using namespace std;

using namespace hft::core::soupbintcp;

struct SoupBinTCPTestContext {
    SoupBinTCPSession session;
    bool login_success = true;
    int data_packets_received = 0;
    bool disconnected = false;
    int rejects_sent = 0;

    SoupBinTCPTestContext() {
        session.set_callbacks(
            [this](const LoginRequestPacket*) { return login_success ? (char)0 : 'A'; },
            [this](const uint8_t*, size_t) { data_packets_received++; },
            [this]() { disconnected = true; },
            [this](const uint8_t* payload, size_t len) {
                if (len == sizeof(LoginRejectedPacket) && payload[2] == 'J') {
                    rejects_sent++;
                }
            }
        );
    }
};

void test_ValidLoginTransition() {
    cout << "[SoupBinTCP] Valid Login Transition...\n";
    SoupBinTCPTestContext ctx;
    LoginRequestPacket login{};
    set_packet_length(&login.header, sizeof(LoginRequestPacket) - 2);
    login.header.type = 'L';
    
    assert(ctx.session.state() == SessionState::WAITING_FOR_LOGIN);
    
    ctx.session.feed_bytes(reinterpret_cast<const uint8_t*>(&login), sizeof(login));
    
    assert(ctx.session.state() == SessionState::LOGGED_IN);
    assert(!ctx.disconnected);
}

void test_RejectedLoginDisconnects() {
    cout << "[SoupBinTCP] Rejected Login Disconnects...\n";
    SoupBinTCPTestContext ctx;
    ctx.login_success = false;
    
    LoginRequestPacket login{};
    set_packet_length(&login.header, sizeof(LoginRequestPacket) - 2);
    login.header.type = 'L';
    
    ctx.session.feed_bytes(reinterpret_cast<const uint8_t*>(&login), sizeof(login));
    
    assert(ctx.session.state() == SessionState::DISCONNECTED);
    assert(ctx.disconnected);
    assert(ctx.rejects_sent == 1);
}

void test_TCPFragmentationReassembly() {
    cout << "[SoupBinTCP] TCP Fragmentation Reassembly...\n";
    SoupBinTCPTestContext ctx;
    // 1. Send Login
    LoginRequestPacket login{};
    set_packet_length(&login.header, sizeof(LoginRequestPacket) - 2);
    login.header.type = 'L';
    ctx.session.feed_bytes(reinterpret_cast<const uint8_t*>(&login), sizeof(login));
    
    // 2. Fragment a Unsequenced packet byte-by-byte
    UnsequencedDataPacket data_pkt{};
    set_packet_length(&data_pkt.header, 1 + 10); // Type (1) + Payload (10)
    data_pkt.header.type = 'U';
    
    vector<uint8_t> payload(10, 0xFF);
    
    vector<uint8_t> stream;
    stream.insert(stream.end(), reinterpret_cast<uint8_t*>(&data_pkt), reinterpret_cast<uint8_t*>(&data_pkt) + sizeof(data_pkt));
    stream.insert(stream.end(), payload.begin(), payload.end());
    
    assert(ctx.data_packets_received == 0);
    
    // Feed one byte at a time (worst case TCP fragmentation)
    for (size_t i = 0; i < stream.size(); ++i) {
        ctx.session.feed_bytes(&stream[i], 1);
        if (i < stream.size() - 1) {
            assert(ctx.data_packets_received == 0); // Should not process until full
        }
    }
    
    // Once the last byte is fed, the packet should dispatch
    assert(ctx.data_packets_received == 1);
}

void test_SequenceNumberParsing() {
    cout << "[SoupBinTCP] Sequence Number Parsing...\n";
    SoupBinTCPTestContext ctx;
    LoginRequestPacket login{};
    set_packet_length(&login.header, sizeof(LoginRequestPacket) - 2);
    login.header.type = 'L';
    memset(login.requested_sequence_number, ' ', 20);
    login.requested_sequence_number[18] = '4';
    login.requested_sequence_number[19] = '2';
    ctx.session.feed_bytes(reinterpret_cast<const uint8_t*>(&login), sizeof(login));
    assert(ctx.session.outbound_seq_num() == 42);
}

int main() {
    test_ValidLoginTransition();
    test_RejectedLoginDisconnects();
    test_TCPFragmentationReassembly();
    test_SequenceNumberParsing();
    cout << "All SoupBinTCP tests passed.\n";
    return 0;
}
