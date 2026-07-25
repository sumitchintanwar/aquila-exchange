#pragma once

#include <hft/net/logical_session.hpp>
#include <array>
#include <cstring>
#include <iostream>

namespace hft::core::session {

constexpr int MAX_CLIENTS = 256;
constexpr int MAX_SOCKETS = 65536; // POSIX standard max FDs

class SessionManager {
public:
    SessionManager() {
        socket_to_client_map_.fill(-1);
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            sessions_[i].client_id = i;
            sessions_[i].reset_socket();
        }
    }

    // Configures a client's static credentials
    void register_client(uint8_t client_id, const char* user, const char* pass) {
        std::memcpy(sessions_[client_id].expected_username, user, 6);
        std::memcpy(sessions_[client_id].expected_password, pass, 10);
    }

    // Step 1: TCP connection established. No auth yet.
    void on_socket_connected(int socket_fd) {
        if (socket_fd < 0 || socket_fd >= MAX_SOCKETS) return;
        // Wait for 'L' packet. Socket is currently untracked logically.
    }

    // Step 2: Client sends SoupBinTCP 'L'
    bool on_login_request(int socket_fd, uint8_t client_id, const char* user, const char* pass, uint64_t requested_seq, uint64_t current_time) {
        if (socket_fd < 0 || socket_fd >= MAX_SOCKETS) return false;
        
        LogicalSession& session = sessions_[client_id];

        // 1. Single Concurrent Login check
        if (session.state != SessionState::DISCONNECTED) {
            std::cout << "[SessionManager] Rejecting split-brain login for client " << (int)client_id << "\n";
            return false;
        }

        // 2. Auth check
        if (std::memcmp(session.expected_username, user, 6) != 0 || 
            std::memcmp(session.expected_password, pass, 10) != 0) {
            return false;
        }

        // 3. Bind the session
        session.physical_socket_fd = socket_fd;
        socket_to_client_map_[socket_fd] = client_id;
        session.last_heartbeat_timestamp = current_time;

        // 4. Sequence check
        if (requested_seq < session.next_expected_sequence) {
            session.state = SessionState::RECOVERING;
            // Trigger TCP Gap Fill...
        } else {
            session.state = SessionState::LOGGED_IN;
            session.next_expected_sequence = requested_seq;
        }

        return true;
    }

    // Fast-path order routing (Must be under 2ns)
    bool on_order_received(int socket_fd, uint64_t current_time) {
        int client_id = socket_to_client_map_[socket_fd];
        if (client_id < 0) return false; // Unauthenticated socket

        LogicalSession& session = sessions_[client_id];
        if (session.state != SessionState::LOGGED_IN) return false; // Not allowed yet

        session.last_heartbeat_timestamp = current_time;
        return true; // Proceed to Risk Gateway
    }

    void on_heartbeat_received(int socket_fd, uint64_t current_time) {
        int client_id = socket_to_client_map_[socket_fd];
        if (client_id >= 0) {
            sessions_[client_id].last_heartbeat_timestamp = current_time;
        }
    }

    // The Dead Peer Detection sweep
    void tick_timeout_sweep(uint64_t current_time) {
        for (int i = 0; i < MAX_CLIENTS; ++i) {
            if (sessions_[i].state == SessionState::LOGGED_IN || sessions_[i].state == SessionState::RECOVERING) {
                if (current_time - sessions_[i].last_heartbeat_timestamp > 3000) {
                    force_disconnect(sessions_[i].physical_socket_fd);
                }
            }
        }
    }

    void force_disconnect(int socket_fd) {
        if (socket_fd < 0 || socket_fd >= MAX_SOCKETS) return;
        
        int client_id = socket_to_client_map_[socket_fd];
        if (client_id >= 0) {
            std::cout << "[SessionManager] Client " << client_id << " timed out. Severing socket " << socket_fd << ".\n";
            sessions_[client_id].reset_socket();
            socket_to_client_map_[socket_fd] = -1;
        }
    }

private:
    std::array<LogicalSession, MAX_CLIENTS> sessions_;
    std::array<int, MAX_SOCKETS> socket_to_client_map_; // O(1) socket to logical translation
};

} // namespace hft::core::session
