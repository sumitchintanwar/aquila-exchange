#include <hft/net/tcp_sender.hpp>
#include <iostream>
#include <vector>
#include <cassert>
#include <cstring>
#include <string>
#include <chrono>

using namespace std;
using namespace hft::core;

struct MockSocket {
    vector<uint8_t> actual_sent_data;
    size_t max_write_size = 1000000;
    bool throw_eagain = false;
    bool hard_error = false;

    ssize_t mock_send(const uint8_t* data, size_t len) {
        if (hard_error) {
#ifdef _WIN32
            WSASetLastError(WSAECONNRESET);
#else
            errno = ECONNRESET;
#endif
            return -1;
        }
        if (throw_eagain) {
#ifdef _WIN32
            WSASetLastError(WSAEWOULDBLOCK);
#else
            errno = EAGAIN;
#endif
            return -1;
        }

        size_t sent = min(len, max_write_size);
        actual_sent_data.insert(actual_sent_data.end(), data, data + sent);
        return sent;
    }
};

void test_fast_path_zero_copy() {
    cout << "[Unit Test] Fast Path (Zero Copy)\n";
    MockSocket sock;
    
    bool needed_called = false;
    bool cleared_called = false;
    string disconnect_reason = "";

    TCPSender sender(1024, 
        [&](const uint8_t* d, size_t l){ return sock.mock_send(d, l); },
        std::function<void()>([&](){ needed_called = true; }),
        std::function<void()>([&](){ cleared_called = true; }),
        [&](const char* r){ disconnect_reason = r; }
    );

    uint8_t msg[] = {0x01, 0x02, 0x03, 0x04};
    sender.send_msg(msg, sizeof(msg));

    assert(sock.actual_sent_data.size() == 4);
    assert(sock.actual_sent_data[0] == 0x01);
    assert(needed_called == false); // No buffering occurred
    assert(sender.get_pending_bytes() == 0);
    
    cout << "  -> Passed\n";
}

void test_partial_write_and_epollout() {
    cout << "[Unit Test] Partial Write & EPOLLOUT\n";
    MockSocket sock;
    sock.max_write_size = 2; // Socket only accepts 2 bytes at a time
    
    bool needed_called = false;
    bool cleared_called = false;

    TCPSender sender(1024, 
        [&](const uint8_t* d, size_t l){ return sock.mock_send(d, l); },
        std::function<void()>([&](){ needed_called = true; }),
        std::function<void()>([&](){ cleared_called = true; }),
        [&](const char* r){ }
    );

    uint8_t msg[] = {0x01, 0x02, 0x03, 0x04};
    sender.send_msg(msg, sizeof(msg));

    // Fast path sent 2 bytes, 2 bytes buffered.
    assert(sock.actual_sent_data.size() == 2);
    assert(sender.get_pending_bytes() == 2);
    assert(needed_called == true);
    assert(cleared_called == false);

    // Event loop says socket is writable
    sock.max_write_size = 10; // Socket can take all now
    sender.on_writable();

    assert(sock.actual_sent_data.size() == 4);
    assert(sender.get_pending_bytes() == 0);
    assert(cleared_called == true);
    
    cout << "  -> Passed\n";
}

void test_eagain_and_ordering() {
    cout << "[Unit Test] EAGAIN and Message Ordering\n";
    MockSocket sock;
    sock.throw_eagain = true; 
    
    TCPSender sender(1024, 
        [&](const uint8_t* d, size_t l){ return sock.mock_send(d, l); },
        std::function<void()>([&](){ }), 
        std::function<void()>([&](){ }), 
        [&](const char* r){ }
    );

    uint8_t msg1[] = {0xAA, 0xAA};
    uint8_t msg2[] = {0xBB, 0xBB};

    sender.send_msg(msg1, sizeof(msg1));
    assert(sock.actual_sent_data.size() == 0);
    assert(sender.get_pending_bytes() == 2);

    // Second message should queue BEHIND msg1, even if socket became writable
    // Because it's already in slow-path mode.
    sock.throw_eagain = false; 
    sender.send_msg(msg2, sizeof(msg2));
    assert(sock.actual_sent_data.size() == 0); // Directly queued, no send() attempted
    assert(sender.get_pending_bytes() == 4);

    // Now flush
    sender.on_writable();
    assert(sock.actual_sent_data.size() == 4);
    assert(sock.actual_sent_data[0] == 0xAA);
    assert(sock.actual_sent_data[2] == 0xBB);
    
    cout << "  -> Passed\n";
}

void test_slow_consumer_disconnect() {
    cout << "[Unit Test] Slow Consumer Disconnect\n";
    MockSocket sock;
    sock.throw_eagain = true; 
    
    string disconnect_reason = "";
    TCPSender sender(8, // Max buffer = 8 bytes
        [&](const uint8_t* d, size_t l){ return sock.mock_send(d, l); },
        std::function<void()>([&](){ }), 
        std::function<void()>([&](){ }),
        [&](const char* r){ disconnect_reason = r; }
    );

    uint8_t msg1[] = "12345678"; // 8 bytes
    sender.send_msg(msg1, 8);
    assert(disconnect_reason == "");

    uint8_t msg2[] = "901"; // 3 bytes -> Total 11 > 8 (capacity)
    sender.send_msg(msg2, 3);
    
    assert(disconnect_reason == "Egress buffer full (Slow Consumer)");
    cout << "  -> Passed\n";
}

void test_benchmark_fast_path() {
    cout << "[Benchmark] Fast Path Sender\n";
    MockSocket sock; // Instantly swallows data
    
    TCPSender sender(65536, 
        [&](const uint8_t* d, size_t l){ return sock.mock_send(d, l); },
        std::function<void()>([&](){ }), 
        std::function<void()>([&](){ }), 
        [&](const char* r){ }
    );

    uint8_t msg[64] = {0}; // Standard cache-line sized message
    
    auto start = chrono::high_resolution_clock::now();
    for(int i = 0; i < 10'000'000; i++) {
        sender.send_msg(msg, sizeof(msg));
    }
    auto end = chrono::high_resolution_clock::now();
    
    double duration = chrono::duration<double, milli>(end - start).count();
    cout << "  Processed 10M sends in " << duration << " ms\n";
    cout << "  -> Passed\n";
}

int main() {
    test_fast_path_zero_copy();
    test_partial_write_and_epollout();
    test_eagain_and_ordering();
    test_slow_consumer_disconnect();
    test_benchmark_fast_path();
    return 0;
}
