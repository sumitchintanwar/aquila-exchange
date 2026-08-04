# Aquila Exchange — Benchmark Report

_Generated: 2026-08-04T20:33:30Z_

> All metrics are **measured values** on the recorded hardware platform.  
> No projected or estimated figures are included.

## Hardware Context

| Property | Value |
|---|---|
| CPU Model | 11th Gen Intel(R) Core(TM) i5-1135G7 @ 2.40GHz |
| Microarchitecture | family=6 model=140 |
| Logical CPUs | 2 |
| Physical Cores | 4 |
| SMT | on |
| Base Frequency | 3.800 GHz |
| Freq Governor | performance |
| NUMA Topology | available: 1 nodes (0)
node 0 cpus: 0 1 2 3 4 5 6 7
node 0 size: 31837 MB |
| Huge Pages | disabled |
| Kernel | 6.8.0-90-generic |
| OS | Ubuntu 22.04.5 LTS |
| Compiler | GCC 11.4.0 |
| Compiler Flags | -O2+ -mavx2 -DNDEBUG |
| C++ Standard | C++20 |

## Latest Results — commit `4c28679`

### Regression-Critical Benchmarks

| Benchmark | N | p50 | p99 | p99.9 | p99.99 | mean | stddev |
|---|---|---|---|---|---|---|---|
| `orderbook_insert` | 1,000,000 | 20.0 ns | 24.0 ns | 63.0 ns | 202.0 ns | 20.4 ns | 42.4 ns |
| `orderbook_cancel` | 1,000,000 | 21.0 ns | 24.0 ns | 33.0 ns | 100.0 ns | 20.8 ns | 45.3 ns |
| `orderbook_match` | 100,000 | 19.0 ns | 29.0 ns | 33.0 ns | 105.0 ns | 19.5 ns | 2.0 ns |
| `risk_validation` | 1,000,000 | 21.0 ns | 40.0 ns | 43.0 ns | 48.0 ns | 23.5 ns | 15.7 ns |
| `wal_append_async` | 1,000,000 | 30.0 ns | 75.0 ns | 19.91 µs | 64.36 µs | 87.6 ns | 1.68 µs |
| `snapshot_save_50k` | 20 | 489.82 µs | 587.80 µs | 589.52 µs | 589.69 µs | 500.88 µs | 44.71 µs |

## Reproducibility

All published benchmark results can be reproduced using:

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++
cmake --build build -j$(nproc)
./build/bench_regression_runner
python scripts/generate_report.py --out docs/metrics/latest_report.md
```

> [!IMPORTANT]
> For fully reproducible nanosecond-scale numbers, run on dedicated bare-metal hardware
> with SMT disabled, the CPU governor set to `performance`, and all background services
> terminated. See `docs/metrics/benchmark_methodology.md` for complete instructions.

## Performance Delta: `2884ace` → `4c28679`

> ✅ = improvement (lower latency)  ⚠️ = regression  — = no change

| Benchmark | p50 Δ | p99 Δ | p99.9 Δ | p99.99 Δ |
|---|---|---|---|---|
| `orderbook_insert` | — (0.0%) | ⚠️ +4.3% | ✅ -21.2% | ✅ -28.1% |
| `orderbook_cancel` | — (0.0%) | — (0.0%) | — (0.0%) | ✅ -7.4% |
| `orderbook_match` | — (0.0%) | ✅ -3.3% | ✅ -2.9% | ✅ -16.0% |
| `risk_validation` | — (0.0%) | — (0.0%) | ✅ -6.5% | ✅ -60.0% |
| `wal_append_async` | — (0.0%) | ⚠️ +102.7% | ✅ -4.3% | ⚠️ +161.8% |
| `snapshot_save_50k` | ⚠️ +8.3% | ✅ -17.7% | ✅ -20.6% | ✅ -20.9% |

## Commit History

| Commit | Timestamp | Benchmarks |
|---|---|---|
| `4c28679` | 2026-08-04T20:33:27Z | 6 benchmark(s) |
| `2884ace` | 2026-08-04T19:15:55Z | 18 benchmark(s) |
| `af0d94d` | 2026-07-25T22:03:25Z | 20 benchmark(s) |
| `unknown` | 2026-07-25T20:59:52.877536Z | 39 benchmark(s) |
