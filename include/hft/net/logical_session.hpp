#pragma once

#include <cstdint>

namespace hft::core::session {

enum class SessionState {
    DISCONNECTED,
    AUTHENTICATING,
    RECOVERING,
    LOGGED_IN,
    GRACEFUL_DISCONNECT
};

struct LogicalSession {
    uint8_t client_id;
    SessionState state;
    
    int physical_socket_fd; // -1 if disconnected
    
    uint64_t next_expected_sequence;
    uint64_t last_heartbeat_timestamp;
    
    // Auth Cache (For O(1) string matching without allocations)
    char expected_username[6];
    char expected_password[10];
    
    void reset_socket() {
        state = SessionState::DISCONNECTED;
        physical_socket_fd = -1;
    }
};

} // namespace hft::core::session
