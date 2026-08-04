# Aquila Exchange — Linux Benchmark Artifacts & Reports

This directory houses the complete, validated benchmark report and supporting artifacts for the **Aquila Exchange Matching Engine** executed on bare-metal Linux.

---

## Directory Organization

```
docs/metrics/linux/
├── README.md                   # This directory index and guide
├── benchmark_report.md         # Full, publication-ready technical benchmark report
├── benchmark_summary.md        # Condensed executive summary table and key findings
├── benchmark_results.json      # Machine-readable JSON execution results (all 15 benchmarks)
├── benchmark_results.csv       # Tabular CSV summary of benchmark runs
├── benchmark.log               # Unified stdout execution log for all benchmarks
├── benchmark_failures.log      # Benchmark failures log & PMU environment notices
├── hardware.json               # Full hardware, kernel, compiler, and CPU topology metadata
├── methodology.md              # Detailed measurement methodology, timing & statistics
├── environment.md              # Hardware, OS, kernel, and compiler specification
├── regression_snapshot.jsonl   # Snapshot of historical regression metrics for this run
├── figures/                    # High-resolution vector charts & diagrams
│   ├── latency_histograms/     # Stage latencies, order mix, symbol scaling distributions
│   ├── throughput/             # Pipeline saturation, WAL replay, thread scaling throughput
│   ├── scaling/                # Order book price-level & depth scaling analysis
│   ├── cache/                  # Cache hierarchy mapping & memory footprints
│   ├── recovery/               # Cold vs. warm start recovery & snapshot tiers
│   └── protocol/               # OUCH/ITCH codec latencies & batch vector scaling
└── raw/                        # Individual raw text outputs for each benchmark executable
    ├── bench_allocator_pressure.txt
    ├── bench_cache_behavior.txt
    ├── bench_depth_scaling.txt
    ├── bench_differential.txt
    ├── bench_e2e_pipeline.txt
    ├── bench_failure_recovery.txt
    ├── bench_longduration.txt
    ├── bench_network_proto.txt
    ├── bench_order_mix.txt
    ├── bench_recovery_detailed.txt
    ├── bench_regression_runner.txt
    ├── bench_snapshot_detailed.txt
    ├── bench_symbol_scaling.txt
    ├── bench_thread_scaling.txt
    └── bench_wal_detailed.txt
```

---

## Key Performance Highlights

| Metric | Measured Baseline (Linux Native) | Target SLA |
|---|---|---|
| **Internal Pipeline Latency (p50)** | **45.0 ns** (In-Memory OUCH→Risk→Book→ITCH) | < 100 ns |
| **Internal Pipeline Latency (p99)** | **71.0 ns** (In-Memory OUCH→Risk→Book→ITCH) | < 200 ns |
| **Single-Core Peak Burst Throughput**| **17.95 Million ops / sec** | > 10.0 M ops/s |
| **Order Book Insertion (p50)** | **20.0 ns** ($\mathcal{O}(1)$ Index) | < 50 ns |
| **Order Cancellation (p50)** | **17.0 ns** ($\mathcal{O}(1)$ Intrusive) | < 50 ns |
| **Pre-Trade Risk Check (p50)** | **22.0 ns** (Bitmask Gateway) | < 50 ns |
| **Allocator Sequential (256MB)** | **17.0 ns** (4M orders, $p99 = 20\text{ ns}$) | < 50 ns |
| **Async WAL Append (p50)** | **30.0 ns** (Non-Blocking Ring) | < 100 ns |
| **Snapshot Restore (100K Book)** | **649.0 µs** (Zero-Copy) | < 5 ms |
| **100M-Op Soak Stability Drift** | **0.00% Drift** (0 Heap Allocations) | 0.00% |

---

## How to Reproduce

Execute the following commands from the repository root on an Ubuntu / Debian Linux system:

```bash
# 1. Compile the Release build with native optimizations
mkdir -p build_linux && cd build_linux
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=g++ -DCMAKE_CXX_FLAGS="-march=native -O3 -flto -DNDEBUG" ..
ninja

# 2. Run the automated Linux benchmark harness pinned to CPU Core 2
cd ..
taskset -c 2 python3 scripts/execute_benchmarks_linux.py
```

For complete methodology and statistical analysis, consult [methodology.md](file:///home/sumit/aquila-exchange/docs/metrics/linux/methodology.md) and [benchmark_report.md](file:///home/sumit/aquila-exchange/docs/metrics/linux/benchmark_report.md).
