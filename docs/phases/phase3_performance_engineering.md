# Design Document: Performance Engineering & Benchmarking (Phase 3)

**Status:** DRAFT
**Author:** Principal Software Engineer, Quantitative Infrastructure
**Audience:** Performance Engineers, Core Developers

## 1. Executive Summary

In our environment, latency is not a single number; it is a distribution. The average (mean) latency is a vanity metric that hides the reality of the system's behavior. We optimize for the tail: the 99th (p99) and 99.9th (p99.9) percentiles. A system with a 1µs average but a 50µs p99 is vastly inferior to a system with a 2µs average and a 3µs p99.

This document defines our rigorous methodology for measuring, tracking, and diagnosing latency across the exchange engine pipeline.

---

## 2. Measurement Architecture

To measure microsecond and nanosecond latencies accurately, standard timekeeping (e.g., `gettimeofday`, `std::chrono::high_resolution_clock`) is insufficient due to VDSO overhead and coarse resolution.

### 2.1 RDTSC (Read Time-Stamp Counter)
We rely exclusively on the `RDTSC` (and `RDTSCP`) hardware instruction. It reads a 64-bit register counting CPU cycles since reset. It executes in ~20 cycles and provides nanosecond-level precision.

**Crucial Constraints:**
1.  **Invariant TSC:** We ensure the OS exposes an "Invariant TSC" (the frequency does not change with CPU throttling/P-states). Checked via `/proc/cpuinfo` (`constant_tsc`, `nonstop_tsc`).
2.  **Core Pinning:** `RDTSC` values can drift slightly between sockets. Because our threads are strictly pinned (Phase 4), measuring delta cycles on the same core is highly accurate.
3.  **Instruction Reordering:** Modern CPUs execute instructions out-of-order. If we don't serialize, the CPU might execute the `RDTSC` instruction *before* the code we are trying to measure.

```cpp
// Secure, serialized cycle counting for micro-benchmarks
inline uint64_t rdtsc_start() {
    unsigned cycles_low, cycles_high;
    // CPUID forces serialization, ensuring all previous instructions are retired.
    asm volatile (
        "cpuid\n\t"
        "rdtsc\n\t"
        : "=a" (cycles_low), "=d" (cycles_high)
        :: "%rbx", "%rcx"
    );
    return ((uint64_t)cycles_high << 32) | cycles_low;
}

inline uint64_t rdtscp_end() {
    unsigned cycles_low, cycles_high;
    // RDTSCP waits until all previous instructions have executed.
    asm volatile(
        "rdtscp\n\t"
        : "=a" (cycles_low), "=d" (cycles_high)
        :: "%rcx"
    );
    return ((uint64_t)cycles_high << 32) | cycles_low;
}
```

---

## 3. The Telemetry Pipeline

We cannot write metrics to disk or `stdout` in the critical path (I/O is blocking and introduces massive latency).

### 3.1 Lock-Free Telemetry
We use a dedicated, pre-allocated, lock-free SPSC ring buffer for telemetry.
1.  **Match Engine (Producer):** At the end of processing an order, it writes the `[Order ID, Ingress Cycle, Egress Cycle]` to the telemetry ring buffer. (Cost: ~5-10 ns).
2.  **Telemetry Thread (Consumer):** A low-priority thread on an isolated non-critical core drains the ring buffer, converts cycles to nanoseconds (using a calibrated frequency multiplier), and populates a histogram.

### 3.2 HdrHistogram
We use a C++ port of `HdrHistogram` to record latency distributions. It maintains a highly compressed array of counters covering a vast dynamic range (e.g., 1 ns to 1 second) with 3 significant figures of precision, requiring zero dynamic allocation during recording.

---

## 4. Benchmark Categories

### 4.1 Tick-to-Trade Latency (End-to-End)
This is the ultimate metric.
*   **Ingress Point:** Hardware timestamp from the NIC (e.g., Solarflare ExaNIC) when the first byte of the inbound TCP packet arrives.
*   **Egress Point:** Hardware timestamp when the first byte of the outbound TCP execution report or UDP multicast market data is put on the wire.

### 4.2 Component Micro-benchmarks
Using Google Benchmark wrapped with our RDTSC macros.
*   **Parser Latency:** Time to parse an inbound OUCH message into the internal `Order` struct.
*   **Matcher Latency:** Time to process an `Insert` vs `Cancel` vs `Modify`.
*   **Queue Latency:** Cost of enqueue/dequeue across the SPSC boundary.

### 4.3 Warm vs. Cold Cache Behavior
HFT systems experience "bursts" of activity followed by micro-lulls.
*   **Warm Cache:** Benchmarking a continuous stream of orders. (Highlights ILP and L1 cache efficiency).
*   **Cold Cache:** Injecting a 100µs sleep between orders. (Simulates waking up and experiencing L2/L3 cache misses). *We often deploy synthetic "cache warmer" threads to continuously touch memory during lulls to mitigate this.*

---

## 5. Performance Regression CI/CD

Performance is treated as a correctness metric. A pull request that increases p99 latency by 5% is a failing build.

### 5.1 The Hardware Lab
We maintain a dedicated, bare-metal server cluster in our CI environment that perfectly mirrors production hardware (identical CPU model, identical BIOS settings, identical OS kernel).

### 5.2 Automated Run
1.  On every PR, the engine is compiled in `Release` mode.
2.  Deployed to the isolated Hardware Lab.
3.  Subjected to a standard 10-million order PCAP replay.
4.  The telemetry thread dumps the resulting HdrHistogram to JSON.

### 5.3 Regression Detection
A Python script compares the PR's histogram against the `master` branch baseline.

```python
# Pseudo-logic for CI Gate
thresholds = { "p50": 0.02, "p99": 0.05, "p99.9": 0.10 } # Allowable % degradation

for percentile in ["p50", "p99", "p99.9"]:
    pr_val = pr_histogram.get_value_at_percentile(percentile)
    base_val = baseline_histogram.get_value_at_percentile(percentile)
    
    degradation = (pr_val - base_val) / base_val
    if degradation > thresholds[percentile]:
        fail_build(f"Regression detected at {percentile}: {degradation*100}% worse.")
```

---

## 6. Common Latency Spikes (The "Gotchas")

When investigating a p99.9 spike, we look for these common culprits:
1.  **OS Page Faults:** Someone used `std::vector::push_back` and triggered a resize, forcing the OS to allocate new memory and zero it out. (Fix: Pre-allocate).
2.  **System Calls:** Someone added a `log_info("Order matched")` in the critical path. (Fix: Move logging to an async queue).
3.  **Thread Migration:** The affinity masks were configured incorrectly, and the kernel moved the matching thread to a new core.
4.  **SMI (System Management Interrupts):** The BIOS stole the CPU to monitor thermals. (Fix: Disable SMI in BIOS, lock CPU frequency to max, disable C-states).
