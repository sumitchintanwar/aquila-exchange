#pragma once

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <type_traits>
#ifdef _WIN32
#include <intrin.h>
#else
#include <emmintrin.h> // For _mm_pause
#endif

namespace hft::core {

template <typename T, size_t Size>
class SPSCRingBuffer {
    static_assert((Size & (Size - 1)) == 0, "Size must be a power of 2");
    static_assert(std::is_trivially_copyable_v<T>, "SPSC Queue only supports trivially copyable types for zero-overhead moves.");

public:
    SPSCRingBuffer() : head_(0), tail_(0) {}

    bool push(const T& item) {
        size_t current_head = head_.load(std::memory_order_relaxed);
        size_t next_head = (current_head + 1) & (Size - 1);

        if (next_head == tail_.load(std::memory_order_acquire)) [[unlikely]] {
            return false; // Queue is full
        }

        data_[current_head] = item;
        head_.store(next_head, std::memory_order_release);
        return true;
    }

    bool pop(T& item) {
        size_t current_tail = tail_.load(std::memory_order_relaxed);

        if (current_tail == head_.load(std::memory_order_acquire)) [[unlikely]] {
            return false; // Queue is empty
        }

        item = data_[current_tail];
        tail_.store((current_tail + 1) & (Size - 1), std::memory_order_release);
        return true;
    }

    // Fullness counters for telemetry
    [[nodiscard]] size_t size() const {
        size_t head = head_.load(std::memory_order_acquire);
        size_t tail = tail_.load(std::memory_order_acquire);
        return (head - tail) & (Size - 1);
    }

    [[nodiscard]] constexpr size_t capacity() const {
        return Size;
    }

    [[nodiscard]] bool is_empty() const {
        return size() == 0;
    }

    [[nodiscard]] bool is_full() const {
        return size() == (Size - 1);
    }

    // Spin wait helper
    static void spin_wait() {
        _mm_pause();
    }

private:
    alignas(64) std::atomic<size_t> head_; // Written by producer
    char pad1_[128]; // Hardware interference padding (prevents adjacent cache line prefetch false-sharing)
    alignas(64) std::atomic<size_t> tail_; // Written by consumer
    char pad2_[128]; // Hardware interference padding
    alignas(64) T data_[Size];
};

} // namespace hft::core
