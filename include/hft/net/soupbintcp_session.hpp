#pragma once

#include <hft/net/soupbintcp_format.hpp>
#include <vector>
#include <cstdint>
#include <cstring>
#include <functional>
#include <iostream>
#include <string>

namespace hft::core::soupbintcp {

enum class SessionState {
    DISCONNECTED,
    WAITING_FOR_LOGIN,
    LOGGED_IN
};

class SoupBinTCPSession {
public:
    // Callbacks for the application layer
    using OnLoginCallback = std::function<char(const LoginRequestPacket*)>; // Return 0 to accept, or a reject reason code (e.g. 'A')
    using OnDataCallback = std::function<void(const uint8_t* payload, size_t length)>;
    using OnDisconnectCallback = std::function<void()>;
    using OnSendCallback = std::function<void(const uint8_t* payload, size_t length)>;

    SoupBinTCPSession() : state_(SessionState::WAITING_FOR_LOGIN), outbound_seq_num_(0) {
        buffer_.reserve(65536);
    }

    void set_callbacks(OnLoginCallback login_cb, OnDataCallback data_cb, OnDisconnectCallback disc_cb, OnSendCallback send_cb = nullptr) {
        on_login_ = login_cb;
        on_data_ = data_cb;
        on_disconnect_ = disc_cb;
        on_send_ = send_cb;
    }

    // Feed raw bytes received from TCP. Handles fragmentation perfectly.
    void feed_bytes(const uint8_t* data, size_t length) {
        if (state_ == SessionState::DISCONNECTED) return;

        buffer_.insert(buffer_.end(), data, data + length);
        process_buffer();
    }

    // Must be called periodically (e.g. every 100ms) to check timeouts
    void tick_heartbeat(uint64_t current_time_ms) {
        if (state_ != SessionState::LOGGED_IN) return;
        
        // If 3000ms passed since last recv, drop connection
        if (current_time_ms - last_recv_time_ms_ > 3000) {
            std::cerr << "[SoupBinTCP] Dead Peer Detected. Triggering disconnect.\n";
            disconnect();
        }
    }

    SessionState state() const { return state_; }
    uint64_t outbound_seq_num() const { return outbound_seq_num_; }

    void force_disconnect() {
        disconnect();
    }

private:
    void process_buffer() {
        while (buffer_.size() >= sizeof(PacketHeader)) {
            const PacketHeader* header = reinterpret_cast<const PacketHeader*>(buffer_.data());
            uint16_t packet_length = get_packet_length(header); // Number of bytes *after* the length field

            // 2 bytes for the length field itself + the length field value
            size_t total_frame_size = sizeof(uint16_t) + packet_length;

            if (buffer_.size() < total_frame_size) {
                break; // We have a partial packet. Wait for more bytes.
            }

            // We have a full packet. Dispatch it.
            dispatch_packet(header, total_frame_size);

            if (buffer_.empty()) {
                break; // Session was disconnected during dispatch
            }

            // Shift the buffer (in production, use a circular ring buffer to avoid reallocation)
            buffer_.erase(buffer_.begin(), buffer_.begin() + total_frame_size);
            
            // Update activity time
            last_recv_time_ms_ = current_time_ms_approx();
        }
    }

    void dispatch_packet(const PacketHeader* header, size_t total_frame_size) {
        switch (header->type) {
            case 'L': { // Login Request
                if (total_frame_size >= sizeof(LoginRequestPacket)) {
                    const LoginRequestPacket* req = reinterpret_cast<const LoginRequestPacket*>(header);
                    if (on_login_) {
                        char reject_code = on_login_(req);
                        if (reject_code == 0) {
                            state_ = SessionState::LOGGED_IN;
                            // Parse requested sequence number (20-byte space-padded ascii)
                            std::string seq_str(req->requested_sequence_number, 20);
                            size_t first_non_space = seq_str.find_first_not_of(' ');
                            if (first_non_space != std::string::npos) {
                                seq_str.erase(0, first_non_space);
                                try {
                                    outbound_seq_num_ = std::stoull(seq_str);
                                } catch (...) {
                                    outbound_seq_num_ = 1;
                                }
                            } else {
                                outbound_seq_num_ = 1;
                            }
                        } else {
                            if (on_send_) {
                                LoginRejectedPacket rej;
                                set_packet_length(&rej.header, sizeof(LoginRejectedPacket) - sizeof(uint16_t));
                                rej.header.type = 'J';
                                rej.reject_reason_code = reject_code;
                                on_send_(reinterpret_cast<const uint8_t*>(&rej), sizeof(rej));
                            }
                            disconnect();
                        }
                    } else {
                        disconnect();
                    }
                }
                break;
            }
            case 'R': { // Client Heartbeat
                // Do nothing, just updates last_recv_time
                break;
            }
            case 'O': { // Logout
                disconnect();
                break;
            }
            case 'U': { // Unsequenced Data
                if (state_ == SessionState::LOGGED_IN && on_data_) {
                    size_t payload_len = total_frame_size - sizeof(PacketHeader);
                    const uint8_t* payload = reinterpret_cast<const uint8_t*>(header) + sizeof(PacketHeader);
                    on_data_(payload, payload_len);
                }
                break;
            }
            default: {
                // Ignore unsupported packets or disconnect
                break;
            }
        }
    }

    void disconnect() {
        state_ = SessionState::DISCONNECTED;
        if (on_disconnect_) on_disconnect_();
        buffer_.clear();
    }

    uint64_t current_time_ms_approx() {
        return 1000; // Mocked for simplicity
    }

    SessionState state_;
    std::vector<uint8_t> buffer_; // In prod: Ring Buffer
    uint64_t outbound_seq_num_;
    uint64_t last_recv_time_ms_{0};

    OnLoginCallback on_login_;
    OnDataCallback on_data_;
    OnDisconnectCallback on_disconnect_;
    OnSendCallback on_send_;
};

} // namespace hft::core::soupbintcp
