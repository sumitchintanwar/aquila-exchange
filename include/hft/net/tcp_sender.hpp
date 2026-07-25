#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>
#include <cstring>
#include <functional>
#include <iostream>
#include <stdexcept>

// Cross-platform error codes for socket non-blocking operations
#ifdef _WIN32
#include <winsock2.h>
#define WOULD_BLOCK WSAEWOULDBLOCK
#else
#include <sys/socket.h>
#include <errno.h>
#define WOULD_BLOCK EAGAIN
#endif

using namespace std;

namespace hft::core {

template <typename SendFunc, typename EventFunc, typename DisconnectFunc>
class TCPSender {
public:
    TCPSender(size_t buffer_capacity, SendFunc send_func, EventFunc on_epollout_needed, 
              EventFunc on_epollout_cleared, DisconnectFunc on_disconnect)
        : capacity_(buffer_capacity), send_func_(send_func), 
          on_epollout_needed_(on_epollout_needed), 
          on_epollout_cleared_(on_epollout_cleared),
          on_disconnect_(on_disconnect),
          head_(0), tail_(0), is_epollout_registered_(false) {
        
        if (capacity_ == 0) throw invalid_argument("Capacity must be > 0");
        
        // Upgrade capacity to next power of 2 for fast masking
        size_t power2_cap = 1;
        while (power2_cap < capacity_) power2_cap *= 2;
        capacity_ = power2_cap;
        
        buffer_.resize(capacity_);
    }

    /**
     * @brief Send a message. Tries the fast-path zero-copy send first.
     */
    void send_msg(const uint8_t* data, size_t len) {
        if (len == 0) return;

        // Slow path: if buffer is already active, we must append to maintain ordering
        if (tail_ > head_) {
            append_to_buffer(data, len);
            return;
        }

        // Fast path: Zero-copy direct send
        ssize_t sent = send_func_(data, len);
        
        if (sent > 0) {
            if (static_cast<size_t>(sent) == len) {
                // Perfect send, no buffering needed.
                return;
            }
            // Partial write. Buffer the rest.
            append_to_buffer(data + sent, len - sent);
            register_epollout();
        } else {
            // sent == -1 (or 0)
            int err = get_last_error();
            if (err == WOULD_BLOCK) {
                // Complete EAGAIN. Buffer all.
                append_to_buffer(data, len);
                register_epollout();
            } else {
                // Hard socket error
                on_disconnect_("Socket error during direct send");
            }
        }
    }

    /**
     * @brief Called by the event loop when the socket becomes writable (EPOLLOUT).
     */
    void on_writable() {
        if (head_ == tail_) {
            // Spurious wakeup or already cleared
            unregister_epollout();
            return;
        }

        size_t available = tail_ - head_;
        
        // We only attempt to send the contiguous chunk (no wrap around support in single send)
        // If it wrapped, we send the first part, and the next EPOLLOUT handles the rest.
        size_t read_idx = head_ & (capacity_ - 1);
        size_t contiguous_chunk = min(available, capacity_ - read_idx);

        ssize_t sent = send_func_(buffer_.data() + read_idx, contiguous_chunk);

        if (sent > 0) {
            head_ += sent;
            
            if (head_ == tail_) {
                // Buffer fully drained
                head_ = 0;
                tail_ = 0;
                unregister_epollout();
            }
        } else {
            int err = get_last_error();
            if (err != WOULD_BLOCK) {
                on_disconnect_("Socket error during buffer flush");
            }
        }
    }

    size_t get_pending_bytes() const {
        return tail_ - head_;
    }

private:
    void append_to_buffer(const uint8_t* data, size_t len) {
        if (tail_ - head_ + len > capacity_) {
            // Slow Consumer: Egress buffer full! Disconnect to protect engine.
            on_disconnect_("Egress buffer full (Slow Consumer)");
            return;
        }

        size_t write_idx = tail_ & (capacity_ - 1);
        size_t first_chunk = min(len, capacity_ - write_idx);

        memcpy(buffer_.data() + write_idx, data, first_chunk);
        if (first_chunk < len) {
            memcpy(buffer_.data(), data + first_chunk, len - first_chunk);
        }

        tail_ += len;
    }

    void register_epollout() {
        if (!is_epollout_registered_) {
            is_epollout_registered_ = true;
            on_epollout_needed_();
        }
    }

    void unregister_epollout() {
        if (is_epollout_registered_) {
            is_epollout_registered_ = false;
            on_epollout_cleared_();
        }
    }

    int get_last_error() {
#ifdef _WIN32
        return WSAGetLastError();
#else
        return errno;
#endif
    }

    size_t capacity_;
    SendFunc send_func_;
    EventFunc on_epollout_needed_;
    EventFunc on_epollout_cleared_;
    DisconnectFunc on_disconnect_;

    size_t head_;
    size_t tail_;
    vector<uint8_t> buffer_;
    bool is_epollout_registered_;
};

} // namespace hft::core
