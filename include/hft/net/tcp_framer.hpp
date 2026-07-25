#pragma once

#include <cstdint>
#include <cstddef>
#include <vector>
#include <cstring>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <cassert>

using namespace std;

namespace hft::core {

/**
 * @brief Zero-Allocation, UB-Free TCP Framer
 * 
 * DESIGN DECISION: Strict Aliasing Compliance
 * Uses memcpy exclusively for reading from the raw socket buffer. 
 * Prevents UB and unaligned access penalties while letting the compiler 
 * optimize to standard registers.
 * 
 * DESIGN DECISION: Circular Buffer with Pre-allocated Scratch
 * Memory wraps around logically. The payload is re-assembled into `scratch_` 
 * guaranteeing zero allocations during the hot path.
 */
template <typename HeaderType>
class TCPFramer {
public:
    // The handler receives the extracted Header and a pointer to the contiguous payload.
    // The payload pointer might point directly into the circular buffer (if contiguous)
    // or into the scratch buffer (if it wrapped around).
    using MessageHandler = function<void(const HeaderType& header, const uint8_t* payload)>;

    TCPFramer(size_t capacity, MessageHandler handler) 
        : capacity_(capacity), handler_(handler), head_(0), tail_(0) {
        
        if (capacity == 0) throw invalid_argument("Capacity must be > 0");

        buffer_.resize(capacity_);
        scratch_.resize(capacity_);
    }

    /**
     * @brief Ingest bytes from a recv() call.
     */
    void ingest(const uint8_t* data, size_t len) {
        if (len > get_available_space()) [[unlikely]] {
            cout << "[ERROR] TCP Buffer Overflow! Dropping connection state.\n";
            reset();
            return;
        }

        // Write to circular buffer safely
        size_t write_idx = tail_ % capacity_;
        size_t first_chunk = min(len, capacity_ - write_idx);
        
        memcpy(buffer_.data() + write_idx, data, first_chunk);
        if (first_chunk < len) {
            memcpy(buffer_.data(), data + first_chunk, len - first_chunk);
        }
        
        tail_ += len;
        parse();
    }

    size_t get_available_space() const {
        return capacity_ - (tail_ - head_);
    }

    void reset() {
        head_ = 0;
        tail_ = 0;
    }

private:
    void parse() {
        while (tail_ - head_ >= sizeof(HeaderType)) {
            HeaderType header;
            
            // 1. Extract header safely (handling wraparound)
            extract_bytes(head_, reinterpret_cast<uint8_t*>(&header), sizeof(HeaderType));
            
            size_t msg_length = header.get_length();

            // 2. Complete Bounds Checking & Malformed Recovery
            if (msg_length > capacity_ || msg_length < sizeof(HeaderType)) [[unlikely]] {
                cout << "[ERROR] Malformed packet (Length: " << msg_length << "). Resetting stream.\n";
                reset();
                return;
            }

            // 3. Incremental parsing: check if full payload is available
            if (tail_ - head_ < msg_length) {
                break; 
            }

            // 4. Extract Payload safely
            size_t payload_length = msg_length - sizeof(HeaderType);
            const uint8_t* payload_ptr = nullptr;

            if (payload_length > 0) {
                size_t payload_start = (head_ + sizeof(HeaderType)) % capacity_;
                if (payload_start + payload_length <= capacity_) [[likely]] {
                    // Fast path: payload is physically contiguous in the ring buffer
                    payload_ptr = buffer_.data() + payload_start;
                } else [[unlikely]] {
                    // Wrap-around path: extract into pre-allocated scratch buffer (zero allocation)
                    extract_bytes(head_ + sizeof(HeaderType), scratch_.data(), payload_length);
                    payload_ptr = scratch_.data();
                }
            }

            // 5. Dispatch
            handler_(header, payload_ptr);

            // 6. Advance
            head_ += msg_length;

            // Prevent integer overflow over weeks of uptime
            if (head_ >= capacity_) [[unlikely]] {
                // Shift indices down while preserving relative distance and modulo state
                size_t wrap_count = head_ / capacity_;
                size_t shift = wrap_count * capacity_;
                head_ -= shift;
                tail_ -= shift;
            }
        }
    }

    void extract_bytes(size_t read_offset, uint8_t* dest, size_t len) const {
        size_t actual_head = read_offset % capacity_;
        size_t first_chunk = min(len, capacity_ - actual_head);
        
        memcpy(dest, buffer_.data() + actual_head, first_chunk);
        
        if (first_chunk < len) {
            memcpy(dest + first_chunk, buffer_.data(), len - first_chunk);
        }
    }

    size_t capacity_;
    MessageHandler handler_;
    size_t head_; // Logical index (grows linearly, modded periodically)
    size_t tail_; // Logical index
    vector<uint8_t> buffer_;
    vector<uint8_t> scratch_;
};

} // namespace hft::core
