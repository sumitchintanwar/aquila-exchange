#pragma once
#include <benchmark/benchmark.h>
#include <hft/diagnostics/perf_counter.hpp>
#include <cstdlib>
#include <string>
#include <iostream>

namespace hft::performance {

/**
 * @class PerfBenchmark
 * @brief CRTP Fixture injecting unmultiplexed PMU hardware counters into Google Benchmark.
 * 
 * Design Decision: We execute surgical `perf_event_open` enabling *inside* the 
 * timing loop. We inject the results into Google Benchmark's `state.counters` map
 * so they natively appear in the JSON/CSV outputs without custom parsing.
 * The HFT_PERF_GROUP environment variable handles the anti-multiplexing strategy.
 */
template <typename Derived>
class PerfBenchmark : public benchmark::Fixture {
protected:
    PerfCounter pmu_instructions;
    PerfCounter pmu_cycles;
    PerfCounter pmu_l1d_misses;
    PerfCounter pmu_branch_misses;
    
    enum class PerfGroup { CORE, MEMORY, BRANCH };
    PerfGroup current_group{PerfGroup::CORE};

public:
    void SetUp(const benchmark::State& state) override {
        // Evaluate the multiplexing strategy via environment variable
        const char* env_group = std::getenv("HFT_PERF_GROUP");
        if (env_group) {
            std::string group(env_group);
            if (group == "MEMORY") current_group = PerfGroup::MEMORY;
            else if (group == "BRANCH") current_group = PerfGroup::BRANCH;
        }

        // Initialize exactly what we need for this pass
        pmu_instructions.init(PerfMetric::INSTRUCTIONS);
        pmu_cycles.init(PerfMetric::CYCLES);
        
        if (current_group == PerfGroup::MEMORY) {
            pmu_l1d_misses.init(PerfMetric::L1D_MISSES);
        } else if (current_group == PerfGroup::BRANCH) {
            pmu_branch_misses.init(PerfMetric::BRANCH_MISSES);
        }

        static_cast<Derived*>(this)->DoSetUp(state);
    }
    
    void TearDown(const benchmark::State& state) override {
        static_cast<Derived*>(this)->DoTearDown(state);
        
        // Push the collected telemetry into Google Benchmark's native reporting engine
        uint64_t instrs = pmu_instructions.read();
        uint64_t cycles = pmu_cycles.read();
        
        // This causes Google Benchmark to emit these fields into the output JSON/CSV
        state.counters["Instructions"] = instrs;
        state.counters["Cycles"] = cycles;
        
        if (cycles > 0) {
            state.counters["IPC"] = static_cast<double>(instrs) / cycles;
        }
        
        if (current_group == PerfGroup::MEMORY) {
            state.counters["L1D_Misses"] = pmu_l1d_misses.read();
        } else if (current_group == PerfGroup::BRANCH) {
            state.counters["Branch_Misses"] = pmu_branch_misses.read();
        }
    }
    
    // Helpers to bound the exact C++ algorithmic execution inside the _ loop
    inline void start_pmu() noexcept {
        pmu_instructions.start();
        pmu_cycles.start();
        if (current_group == PerfGroup::MEMORY) pmu_l1d_misses.start();
        if (current_group == PerfGroup::BRANCH) pmu_branch_misses.start();
    }
    
    inline void stop_pmu() noexcept {
        pmu_instructions.stop();
        pmu_cycles.stop();
        if (current_group == PerfGroup::MEMORY) pmu_l1d_misses.stop();
        if (current_group == PerfGroup::BRANCH) pmu_branch_misses.stop();
    }
};

} // namespace hft::performance
