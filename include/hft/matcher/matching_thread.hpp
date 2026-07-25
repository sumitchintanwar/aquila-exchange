#pragma once

#include <hft/net/spsc_queue.hpp>
#include <hft/net/sharded_router.hpp>
#include <hft/utils/config.hpp>
#include <thread>
#include <atomic>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

#include <hft/utils/numa.hpp>

namespace hft::core {

template<typename Traits = ProductionTraits>
class MatchingThread {
public:
    MatchingThread(size_t shard_id, SPSCRingBuffer<OrderMsg, Traits::SpscQueueSize>* queue, int core_id = -1)
        : shard_id_(shard_id), queue_(queue), running_(false) {
            if (core_id == -1) {
                static std::atomic<int> next_core{2};
                core_id_ = next_core.fetch_add(1, std::memory_order_relaxed);
            } else {
                core_id_ = core_id;
            }
        }

    ~MatchingThread() {
        stop();
    }

    void start() {
        running_ = true;
        thread_ = std::thread(&MatchingThread::run, this);
    }

    void stop() {
        running_ = false;
        if (thread_.joinable()) {
            thread_.join();
        }
    }

    size_t get_processed_count() const {
        return processed_count_.load(std::memory_order_relaxed);
    }

private:
    void pin_thread_to_core() {
        numa::bind_thread_to_core(core_id_);
        
#ifdef _WIN32
        SetPriorityClass(GetCurrentProcess(), REALTIME_PRIORITY_CLASS);
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
#else
        struct sched_param param;
        param.sched_priority = 99;
        if (sched_setscheduler(0, SCHED_FIFO, &param) != 0) {
            std::cerr << "[WARNING] Failed to elevate to SCHED_FIFO. Are you root?\n";
        }
#endif
    }

    void run() {
        pin_thread_to_core();

        OrderMsg msg;
        while (running_.load(std::memory_order_relaxed)) {
            if (queue_->pop(msg)) {
                // For this architecture demo, we just increment a counter to verify throughput and thread-safety.
                processed_count_.fetch_add(1, std::memory_order_relaxed);
            } else {
                // Spin wait to keep CPU hot and reduce wake-up latency
                SPSCRingBuffer<OrderMsg, Traits::SpscQueueSize>::spin_wait();
            }
        }
    }

    size_t shard_id_;
    SPSCRingBuffer<OrderMsg, Traits::SpscQueueSize>* queue_;
    int core_id_;
    std::atomic<bool> running_;
    std::thread thread_;
    alignas(64) std::atomic<size_t> processed_count_{0};
};

} // namespace hft::core
