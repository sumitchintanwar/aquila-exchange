#pragma once
#include <benchmark/benchmark.h>
#include <iostream>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#include <sched.h>
#endif

namespace hft::performance {

// Provides hardware thread pinning for deterministic benchmarks
inline void pin_to_core(int core_id = 0) {
#ifdef _WIN32
    DWORD_PTR mask = (static_cast<DWORD_PTR>(1) << core_id);
    if (SetThreadAffinityMask(GetCurrentThread(), mask) == 0) {
        std::cerr << "Failed to pin thread to core " << core_id << "\n";
    }
#else
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(core_id, &cpuset);
    pthread_t current_thread = pthread_self();
    if (pthread_setaffinity_np(current_thread, sizeof(cpu_set_t), &cpuset) != 0) {
        std::cerr << "Failed to pin thread to core " << core_id << "\n";
    }
#endif
}

// CRTP Base Class for Microbenchmarks
template <typename Derived>
class Microbenchmark : public benchmark::Fixture {
public:
    void SetUp(const benchmark::State& state) override {
        // Enforce core affinity to eliminate OS scheduler jitter
        pin_to_core(0);
        static_cast<Derived*>(this)->DoSetUp(state);
    }
    
    void TearDown(const benchmark::State& state) override {
        static_cast<Derived*>(this)->DoTearDown(state);
    }
};

// CRTP Base Class for End-to-End Macrobenchmarks
template <typename Derived>
class Macrobenchmark : public benchmark::Fixture {
public:
    void SetUp(const benchmark::State& state) override {
        // Enforce core affinity to eliminate OS scheduler jitter
        pin_to_core(0);
        static_cast<Derived*>(this)->DoSetUp(state);
    }
    
    void TearDown(const benchmark::State& state) override {
        static_cast<Derived*>(this)->DoTearDown(state);
    }
};

} // namespace hft::performance
