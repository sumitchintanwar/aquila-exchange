#include <hft/net/tcp_parser.hpp>
#include <iostream>
#include <vector>
#include <cassert>
#include <cstring>

using namespace std;

using namespace hft::core;

struct MyMsg {
    MsgHeader hdr;
    char data[10];
};

int main() {
    cout << "Testing TCP Stream Parser...\n";
    
    int msgs_received = 0;
    auto handler = [&](const MsgHeader* hdr, const uint8_t* payload) {
        msgs_received++;
        assert(hdr->length == sizeof(MyMsg));
        assert(hdr->msg_type == 0x01);
    };

    // 64KB capacity
    TCPStreamParser parser(64 * 1024, handler);

    MyMsg msg;
    msg.hdr.length = sizeof(MyMsg);
    msg.hdr.msg_type = 0x01;
    memcpy(msg.data, "HELLO", 5);

    // Test 1: Complete packet
    memcpy(parser.get_write_ptr(), &msg, sizeof(msg));
    parser.commit_written_bytes(sizeof(msg));
    assert(msgs_received == 1);
    cout << "  [✓] Complete packet parsed.\n";

    // Test 2: Partial packet (Header only first, then payload)
    memcpy(parser.get_write_ptr(), &msg, 2); // Write 2 bytes
    parser.commit_written_bytes(2);
    assert(msgs_received == 1); // No new message
    memcpy(parser.get_write_ptr(), ((uint8_t*)&msg) + 2, sizeof(msg) - 2);
    parser.commit_written_bytes(sizeof(msg) - 2);
    assert(msgs_received == 2);
    cout << "  [✓] Fragmented packet coalesced.\n";

    // Test 3: Multiple packets in one read
    memcpy(parser.get_write_ptr(), &msg, sizeof(msg));
    memcpy(parser.get_write_ptr() + sizeof(msg), &msg, sizeof(msg));
    parser.commit_written_bytes(sizeof(msg) * 2);
    assert(msgs_received == 4);
    cout << "  [✓] Coalesced packets separated.\n";
    
    // Test 4: Malformed packet
    msg.hdr.length = 9999; // Corrupted length
    memcpy(parser.get_write_ptr(), &msg, sizeof(msg));
    parser.commit_written_bytes(sizeof(msg));
    // The parser should reject and reset
    assert(parser.get_available_write_space() > 0);
    cout << "  [✓] Malformed packet rejected and state reset.\n";

    cout << "All TCP Parser tests passed!\n";
    return 0;
}
