#pragma once

#include <hft/storage/wal_writer.hpp>
#include <hft/net/spsc_queue.hpp>
#include <thread>
#include <atomic>
#include <cstring>
#include <iostream>

namespace hft::core {

struct AsyncWalEvent {
    uint64_t gsn;
    uint64_t timestamp;
    WalMessageType type;
    uint32_t payload_length;
    // Pre-allocated array to copy payload by value, ensuring lifetime safety
    // across thread boundaries. Size 64 is sufficient for Order (64 bytes).
    uint8_t payload_data[64];
};

class AsyncWalWriter {
public:
    AsyncWalWriter(const std::string& filepath, FlushPolicy policy) 
        : writer_(filepath, policy), running_(true) {
        
        worker_ = std::thread([this]() {
            AsyncWalEvent event;
            while (running_.load(std::memory_order_relaxed)) {
                if (queue_.pop(event)) {
                    writer_.append(event.gsn, event.timestamp, event.type, event.payload_data, event.payload_length);
                } else {
                    SPSCRingBuffer<AsyncWalEvent, 65536>::spin_wait();
                }
            }
            
            // Drain queue on shutdown
            while (queue_.pop(event)) {
                writer_.append(event.gsn, event.timestamp, event.type, event.payload_data, event.payload_length);
            }
            writer_.flush();
        });
    }

    ~AsyncWalWriter() {
        running_.store(false, std::memory_order_release);
        if (worker_.joinable()) {
            worker_.join();
        }
    }

    void append(uint64_t gsn, uint64_t timestamp, WalMessageType type, const void* payload, uint32_t payload_length) {
        if (payload_length > 64) {
            std::cerr << "FATAL: AsyncWalWriter payload exceeds 64 bytes." << std::endl;
            return;
        }

        AsyncWalEvent event;
        event.gsn = gsn;
        event.timestamp = timestamp;
        event.type = type;
        event.payload_length = payload_length;
        std::memcpy(event.payload_data, payload, payload_length);
        
        // Spin-wait if the background thread is falling behind
        while (!queue_.push(event)) {
            SPSCRingBuffer<AsyncWalEvent, 65536>::spin_wait();
        }
    }

    void flush() {
        // Since it's async, we just wait until the queue drains.
        // A true implementation might use a condition variable, but spin-wait is fine for HFT shutdown.
        AsyncWalEvent event;
        while (queue_.pop(event)) {
            writer_.append(event.gsn, event.timestamp, event.type, event.payload_data, event.payload_length);
        }
        writer_.flush();
    }

private:
    WalWriter writer_;
    SPSCRingBuffer<AsyncWalEvent, 65536> queue_;
    std::atomic<bool> running_;
    std::thread worker_;
};

} // namespace hft::core
