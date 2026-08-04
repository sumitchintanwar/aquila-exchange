# Benchmark Methodology

## Overview

This document describes the complete measurement methodology used across the Aquila Exchange Engine benchmark suite. All reported metrics are **measured values** on a specific, recorded hardware platform. No projected or estimated figures are presented anywhere in this suite.

> [!IMPORTANT]
> If a metric has not been measured on a specific platform, it is clearly labelled **not collected**. It is never replaced by an expected or theoretical value.

---

## Reproducibility

All published benchmark results can be reproduced using:

```bash
# 1. Configure with Release optimizations
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++

# 2. Build the regression runner and system benchmarks
cmake --build build -j$(nproc)

# 3. Run regression benchmarks (appends to history)
numactl --cpunodebind=0 --membind=0 ./build/bench_regression_runner

# 4. Generate the human-readable report
python scripts/generate_report.py --out docs/metrics/latest_report.md
```

> [!NOTE]
> For **fully reproducible nanosecond-scale numbers**, run on dedicated bare-metal hardware with all of the conditions described in the [Operating Conditions](#operating-conditions) section. GitHub Actions runners are virtualized and introduce measurement jitter; they are suitable for regression *direction* detection but not for absolute numbers.

---

## Hardware Context

Every benchmark run records the complete hardware context alongside timing results. This makes numbers unambiguous when comparing results across machines or time:

| Field | How Collected |
|---|---|
| CPU model | `/proc/cpuinfo` `model name` (Linux), `wmic cpu` (Windows) |
| Microarchitecture | `lscpu` family/model fields |
| Logical CPUs | `nproc` |
| Physical cores | `/proc/cpuinfo` `cpu cores` |
| SMT on/off | `/sys/devices/system/cpu/smt/active` |
| CPU frequency governor | `/sys/devices/system/cpu/cpu0/cpufreq/scaling_governor` |
| Base frequency | `/proc/cpuinfo` `cpu MHz` |
| NUMA topology | `numactl --hardware` |
| Huge pages status | `/proc/meminfo` `HugePages_Total` + `Hugepagesize` |
| Kernel version | `uname -r` |
| OS | `lsb_release -ds` |
| Compiler | `__clang_major__` / `__GNUC__` compile-time macros |
| Compiler flags | `__OPTIMIZE__`, `__AVX2__`, `NDEBUG`, etc. (compile-time) |
| C++ standard | `__cplusplus` |

The `hardware_context.hpp` header implements collection and serializes everything to JSON as part of every regression history record.

---

## Operating Conditions

For reproducible nanosecond-scale measurements, the following environment must be configured before running benchmarks. These conditions are stated explicitly, not assumed.

### CPU Isolation

```bash
# Isolate CPU core 1 from the OS scheduler (requires kernel cmdline isolcpus=1)
# Then pin the benchmark:
taskset -c 1 ./bench_e2e_pipeline
```

Alternatively, use `numactl`:
```bash
numactl --cpunodebind=0 --membind=0 ./bench_e2e_pipeline
```

### CPU Frequency Scaling

Set the governor to `performance` to prevent frequency transitions mid-benchmark:

```bash
# Linux
for cpu in /sys/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
    echo performance | sudo tee $cpu
done

# Verify
cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor
# Expected: performance
```

### Turbo Boost

Disable Turbo Boost for consistent, non-bursty frequencies:

```bash
# Intel
echo 1 | sudo tee /sys/devices/system/cpu/intel_pstate/no_turbo

# AMD
echo 0 | sudo tee /sys/devices/system/cpu/cpufreq/boost
```

### SMT (Hyper-Threading)

Disable SMT to prevent L1/L2 cache interference from sibling threads:

```bash
echo off | sudo tee /sys/devices/system/cpu/smt/control
```

### Huge Pages

Enable 2MB huge pages for consistent TLB behavior:

```bash
sudo sysctl -w vm.nr_hugepages=512
grep HugePages /proc/meminfo
```

### Background Processes

Terminate CPU-intensive background services before running benchmarks:

```bash
# Stop common sources of interference
sudo systemctl stop snapd irqbalance thermald ModemManager
# Disable NMI watchdog
echo 0 | sudo tee /proc/sys/kernel/nmi_watchdog
```

### perf_event_open Access

Required for `bench_cache_behavior`:

```bash
sudo sysctl -w kernel.perf_event_paranoid=0
```

---

## CPU Warm-Up

Every benchmark performs a **warm-up phase** before recording samples. This ensures:
- Instruction caches are populated
- Branch predictor state is stable
- JIT compilation (not applicable here, but good practice)
- OS lazy page faults are resolved

### Implementation

The regression runner and system benchmarks warm up by running the first 10% of iterations (or a minimum of 10,000 operations) before calling `stats.reset()` and beginning the measurement window.

For example, in `bench_orderbook_insert`:
```cpp
// Warm-up: 10K insertions before timing starts
for (size_t i = 0; i < 10'000; ++i) book.insert(seed_orders[i]);

// Measurement window
LatencyStats stats(N);
for (size_t i = 0; i < N; ++i) {
    uint64_t t0 = now_ns();
    book.insert(orders[i]);
    stats.record(now_ns() - t0);
}
```

---

## Cache Warm-Up

For benchmarks that exercise memory-bound paths (e.g. order book insert, snapshot load), the working set is fully populated before timing begins.

- **Order book benchmarks**: All orders are pre-allocated and pre-populated into the slab before the measurement loop.
- **Snapshot benchmarks**: The snapshot file is fully written before restore timing starts.
- **WAL replay benchmarks**: The WAL file is flushed to disk before replay timing starts.

This prevents cold-cache first-access latency from contaminating the steady-state measurement.

---

## Iteration Counts

| Benchmark | N (samples) | Rationale |
|---|---|---|
| Order book insert/cancel | 1,000,000 | Sufficient for stable p99.99 |
| Risk validation | 1,000,000 | Covers p99.99 with < 1% estimation error |
| WAL append (async) | 1,000,000 | Captures batch accumulation behavior |
| Snapshot save/restore | 10–200 reps | I/O bound; more reps don't reduce I/O jitter |
| E2E pipeline | 500,000 | Memory pool limits; covers p99.9 well |
| Thread scaling | 2,000,000 total | Distributed across thread counts |

For a sample size N, the estimated p99 error is approximately ±2σ/√N. At N=1,000,000 and σ≈10ns, the p99 estimate has an error of ±0.02ns — well within practical significance.

---

## Outlier Handling

We intentionally **do not remove outliers**. The reason:

In HFT systems, tail latency events — caused by TLB misses, OS scheduler interrupts, NUMA remote accesses, or cache evictions — are **real production events**. p99.9 and p99.99 exist precisely to capture them.

What we do report:
- **max**: the single worst observation, which may reveal extreme outliers
- **stddev**: measures spread; a high stddev relative to mean flags a heavy tail
- **p99.99**: the 99.99th percentile is a better outlier measure than max for large N

Outlier removal would understate worst-case latency and misrepresent the system's behavior under production conditions.

---

## Confidence Intervals

This benchmark suite does not currently report confidence intervals for the following reasons:

1. **Percentiles are not means**: Standard confidence interval formulas (CLT-based) apply to means. Percentile confidence intervals require bootstrapping, which is expensive for N=1M samples.
2. **Reproducibility is the tool**: Rather than CI bands, we provide full repeatability. The recommended approach is to run the benchmark 3 times and compare medians across runs.
3. **Hardware context is explicit**: The largest source of variation is hardware state (governor, SMT, background load), not statistical sampling error. Recording hardware context and controlling the environment is more valuable than CI bands.

If CI is required for a specific analysis, use the [percentile bootstrap](https://en.wikipedia.org/wiki/Bootstrapping_(statistics)) on the raw samples in `regression_history.jsonl`.

---

## Timing Infrastructure

All benchmarks use `std::chrono::steady_clock` via the `now_ns()` utility in `latency_stats.hpp`:

```cpp
inline uint64_t now_ns() noexcept {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count());
}
```

On Linux with `CLOCK_MONOTONIC`, this is typically a `rdtsc`-based syscall with ~5–10ns overhead per call, which is included in every per-operation latency measurement.

### Compiler Barriers

To prevent dead-code elimination, outputs are captured as `volatile` reads or passed through `benchmark::DoNotOptimize()` (in Google Benchmark micro-benchmarks).

---

## Percentile Computation

We use the **nearest-rank interpolated** method:

```
index = (pct / 100) * (N - 1)
value = samples[⌊index⌋] * (1 - frac) + samples[⌈index⌉] * frac
where frac = index - ⌊index⌋
```

Samples are sorted in-place once before all percentile computations. This is an offline analysis step that does not affect the hot path.

---

## Hardware Counter Collection

`bench_cache_behavior` uses `perf_event_open(2)` on Linux to collect:

| Counter | perf type | Metric derived |
|---|---|---|
| CPU cycles | `PERF_COUNT_HW_CPU_CYCLES` | — |
| Instructions | `PERF_COUNT_HW_INSTRUCTIONS` | IPC = instructions / cycles |
| LLC misses | `PERF_COUNT_HW_CACHE_MISSES` | per-op LLC miss rate |
| Branch misses | `PERF_COUNT_HW_BRANCH_MISSES` | per-op branch miss rate |
| L1D misses | `PERF_TYPE_HW_CACHE + L1D` | per-op L1 miss rate |
| L2/LLC read misses | `PERF_TYPE_HW_CACHE + LL` | per-op L2 miss rate |
| DTLB misses | `PERF_TYPE_HW_CACHE + DTLB` | per-op DTLB miss rate |
| ITLB misses | `PERF_TYPE_HW_CACHE + ITLB` | per-op ITLB miss rate |

### Platform Behaviour

| Platform | Status |
|---|---|
| **Linux (bare metal)** | Full counter collection. Requires `kernel.perf_event_paranoid ≤ 0`. |
| **Linux (VM / container)** | Counter collection may be partially or fully unavailable depending on hypervisor PMU virtualization support. The benchmark prints a warning and falls back gracefully. |
| **Windows** | Counter collection is skipped. A clear `[SKIP]` notice is printed. ETW/VTune can be used externally. |
| **macOS** | Counter collection is skipped. Instruments.app or `perf` on M-series can be used externally. |

Graceful degradation means the workload still runs for timing on all platforms — only counter collection is skipped. No silent failures.

> [!WARNING]
> Hardware counter availability varies by CPU microarchitecture and hypervisor. AMD EPYC and Intel Xeon differ in counter grouping constraints. Results from one platform must not be directly compared with another unless the hardware context fields are identical.

---

## Cross-Platform Degradation Matrix

| Feature | Linux (bare metal) | Linux (VM) | Windows | macOS |
|---|---|---|---|---|
| Timing (ns) | ✅ Full | ✅ Full | ✅ Full | ✅ Full |
| L1/L2/LLC misses | ✅ Measured | ⚠️ Hypervisor-dependent | ❌ Skipped | ❌ Skipped |
| DTLB/ITLB misses | ✅ Measured | ⚠️ Hypervisor-dependent | ❌ Skipped | ❌ Skipped |
| IPC | ✅ Measured | ⚠️ Hypervisor-dependent | ❌ Skipped | ❌ Skipped |
| Branch misses | ✅ Measured | ⚠️ Hypervisor-dependent | ❌ Skipped | ❌ Skipped |
| CPU governor control | ✅ Full | ⚠️ Limited | ❌ N/A | ❌ N/A |
| NUMA pinning | ✅ `numactl` | ⚠️ Limited | ⚠️ API only | ❌ N/A |
| Huge pages | ✅ `/proc/meminfo` | ⚠️ Config-dependent | ⚠️ Large Pages API | ❌ N/A |
| SMT disable | ✅ `/sys/cpu/smt` | ❌ Not possible | ❌ Not possible | ❌ N/A |

---

## Regression History

`bench_regression_runner` writes benchmark results to `docs/metrics/regression_history.jsonl`. Each line is a self-contained JSON record including **hardware context**, run metadata, and all tail statistics:

```json
{
  "cpu_model": "Intel(R) Xeon(R) Gold 6154 CPU @ 3.00GHz",
  "microarch": "family=6 model=85",
  "logical_cpus": 36,
  "physical_cores": 18,
  "smt": "on",
  "base_freq_ghz": 3.002,
  "freq_governor": "performance",
  "numa": "available: 2 nodes (0-1)",
  "hugepages": "enabled (2 MB)",
  "kernel": "5.15.0-88-generic",
  "os": "Ubuntu 22.04.3 LTS",
  "compiler": "Clang 16.0.6",
  "compiler_flags": "-O2+ -mavx2 -DNDEBUG",
  "cpp_std": "C++20",
  "ts": "2026-07-26T00:00:00Z",
  "commit": "a1b2c3d",
  "branch": "main",
  "benchmark": "orderbook_insert",
  "n": 1000000,
  "p50_ns": 13.8,
  "p99_ns": 22.4,
  "p999_ns": 45.0,
  "p9999_ns": 312.0,
  ...
}
```

### Continuous Regression Gate

`scripts/check_regression.py` compares the latest commit's results against the prior commit. CI fails if any gated benchmark's **p99** grows beyond **5%** (with a 2% noise floor to prevent jitter-induced failures):

```bash
python scripts/check_regression.py --threshold 5.0 --metric p99_ns --noise-floor 2.0
```

See `.github/workflows/bench_regression_gate.yml` for the full CI definition.

---

## Differential Benchmarking

`bench_differential.cpp` measures before/after each key optimization to verify it had a measurable, reproducible effect:

| Optimization | Before | After |
|---|---|---|
| Slab allocator | `new Order{}` per insert | `SlabAllocator` bump allocation |
| Branchless validation | Explicit 4-branch if-chain | `PreTradeRiskGateway` pipeline |
| SIMD parsing | Manual byte-by-byte extraction | Compiler-optimized accessors |
| O(1) cancel | Linear vector scan by order ID | Intrusive pointer O(1) unlink |
| NUMA-local allocation | Scattered heap (`new`/`delete`) | Contiguous `SlabAllocator` block |

---

## Benchmark Inventory

### Level 1 — Micro Benchmarks (`benchmarks/micro/`)

Individual subsystem isolation using Google Benchmark. Reports Google Benchmark's built-in averages (mean, median, stddev).

### Level 2 — System Benchmarks (`benchmarks/system/`)

End-to-end and scaling benchmarks with full tail statistics via `LatencyStats`.

| File | What it measures |
|---|---|
| `bench_e2e_pipeline` | Wire-to-wire latency per stage + throughput scaling 1K → 10M ops/sec |
| `bench_order_mix` | 5 order mix scenarios with tail stats |
| `bench_symbol_scaling` | 1 → 10K simultaneous symbols |
| `bench_depth_scaling` | Price level (10–10K) and order depth (10–100K) |
| `bench_wal_detailed` | Append, batch, fsync latency + replay throughput |
| `bench_snapshot_detailed` | Save/restore latency, size, compression ratio |
| `bench_recovery_detailed` | Cold/warm start, snapshot restore, WAL replay |
| `bench_network_proto` | OUCH/ITCH/SoupBinTCP serialize + deserialize, batch scaling |
| `bench_cache_behavior` | Measured hardware PMU counters (Linux) |
| `bench_thread_scaling` | 1–32 producer threads throughput + latency |
| `bench_failure_recovery` | Crash, corruption, truncation recovery |
| `bench_differential` | Before/after each optimization |

### Stability (`benchmarks/soak/`)

| File | What it measures |
|---|---|
| `bench_soak` | 100M-order correctness + throughput stability |
| `bench_longduration` | 100M-op stability test: latency drift, allocator watermark, fragmentation |

> [!NOTE]
> `bench_longduration` is a **high-speed stability stress test** using 100 million operations. It is **not** described as a 24-hour soak test. Only a benchmark that runs for 24 real hours may carry that description.

### Regression (`benchmarks/regression/`)

| File | Purpose |
|---|---|
| `bench_regression_runner` | Runs 6 critical benchmarks; appends to `regression_history.jsonl` |
| `bench_regression_store.hpp` | Header-only history writer with hardware context embedding |

---

## What We Do NOT Report

- **Projected values** — metrics labelled "expected" or "estimated" without a corresponding measurement.
- **Theoretical peaks** — e.g. "theoretical throughput at zero latency."
- **Numbers from other systems** — all values are measured on the recorded hardware context.
- **24-hour soak results** — unless the benchmark literally ran for 24 hours.

If a metric cannot be collected on the current platform, it is **omitted** with an explanatory notice.
