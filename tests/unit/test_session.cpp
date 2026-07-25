#include <iostream>
#include <cassert>
#include <hft/net/session_manager.hpp>

using namespace std;

using namespace hft::core::session;

struct SessionManagerTestContext {
    SessionManager manager;

    SessionManagerTestContext() {
        manager.register_client(7, "JANE  ", "SECUREPASS");
    }
};

void test_SuccessfulLogin() {
    cout << "[SessionManager] Successful Login...\n";
    SessionManagerTestContext ctx;
    int socket_fd = 14;
    ctx.manager.on_socket_connected(socket_fd);
    
    // Login with Seq 1
    bool success = ctx.manager.on_login_request(socket_fd, 7, "JANE  ", "SECUREPASS", 1, 100);
    assert(success);
    
    // Test Order Routing
    assert(ctx.manager.on_order_received(socket_fd, 105));
}

void test_BadCredentials() {
    cout << "[SessionManager] Bad Credentials...\n";
    SessionManagerTestContext ctx;
    int socket_fd = 14;
    bool success = ctx.manager.on_login_request(socket_fd, 7, "HACKER", "SECUREPASS", 1, 100);
    assert(!success);
    assert(!ctx.manager.on_order_received(socket_fd, 105)); // Dropped
}

void test_SingleConcurrentLoginRejection() {
    cout << "[SessionManager] Single Concurrent Login Rejection...\n";
    SessionManagerTestContext ctx;
    // Machine 1 logs in
    int socket1 = 14;
    assert(ctx.manager.on_login_request(socket1, 7, "JANE  ", "SECUREPASS", 1, 100));
    
    // Machine 2 tries to login with same creds
    int socket2 = 42;
    assert(!ctx.manager.on_login_request(socket2, 7, "JANE  ", "SECUREPASS", 1, 150));
    
    // Machine 1 can still trade
    assert(ctx.manager.on_order_received(socket1, 155));
    // Machine 2 is dropped
    assert(!ctx.manager.on_order_received(socket2, 155));
}

void test_DeadPeerDetectionGuillotine() {
    cout << "[SessionManager] Dead Peer Detection...\n";
    SessionManagerTestContext ctx;
    int socket = 14;
    ctx.manager.on_login_request(socket, 7, "JANE  ", "SECUREPASS", 1, 100);
    
    // Valid trade at T=150
    assert(ctx.manager.on_order_received(socket, 150));
    
    // Time jumps to T=4000 (3850ms without heartbeat)
    ctx.manager.tick_timeout_sweep(4000);
    
    // Trade should fail because socket was severed
    assert(!ctx.manager.on_order_received(socket, 4001));
    
    // Client re-establishes TCP (new socket)
    int new_socket = 99;
    assert(ctx.manager.on_login_request(new_socket, 7, "JANE  ", "SECUREPASS", 2, 4010));
    assert(ctx.manager.on_order_received(new_socket, 4020));
}

int main() {
    test_SuccessfulLogin();
    test_BadCredentials();
    test_SingleConcurrentLoginRejection();
    test_DeadPeerDetectionGuillotine();
    cout << "All SessionManager tests passed.\n";
    return 0;
}
