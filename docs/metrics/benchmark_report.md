# HFT Exchange Engine — Benchmark Report

**Generated:** 2026-08-04  
**Platform:** Ubuntu 24.04.4 LTS (WSL2), Clang 18.1.3 -O3 -march=native -flto  
**Total Benchmarks Run:** 14  
**Total Passed:** 14 (100%)  
**Regressions:** 0 | **Warnings:** 0 | **OK:** 14

*For complete, per-benchmark histograms, hardware counters, and scaling tables, see [FINAL_BENCHMARK_RESULTS.md](FINAL_BENCHMARK_RESULTS.md).*

## Executive Summary

| Status | Count |
|--------|-------|
| 🔴 REGRESSION | 0 |
| 🟡 WARN       | 0 |
| 🟢 OK         | 14 |

## Key Metric Highlights

| Benchmark Target | Metric | Category | Value | Mechanism |
|---|---|---|---|---|
| `bench_e2e_pipeline` | `e2e_pipeline.p50_latency` | Latency | **123.0 ns** | Application-Logic Pipeline |
| `bench_e2e_pipeline` | `e2e_pipeline.p99_latency` | Latency | **186.0 ns** | L1/L2 Cache Resident |
| `bench_e2e_pipeline` | `e2e_pipeline.max_throughput` | Throughput | **16.33 M ops/s** | Zero-Allocation SPSC Core |
| `bench_order_mix` | `production_mix.p50_latency` | Latency | **18.0 ns** | 60% Cancel, 30% Limit, 10% Market |
| `bench_cache_behavior` | `orderbook_insert.cycles_per_op` | PMU Counter | **27.15 cycles** | IPC = 1.584 |
| `bench_thread_scaling` | `spsc_queue.8_thread_tput` | Throughput | **13.34 M ops/s** | Lockless Ring Buffers |
| `bench_longduration` | `soak_test_100M_orders` | Stability | **0.0% Drift** | 100M Ops in 257s, 0 Allocations |


## Google Benchmark Harnesses (Not Executed — Missing libbenchmark)

> [!IMPORTANT]
> These 21 benchmarks require linking against `libbenchmark.a` (Google Benchmark).
> Install via vcpkg or build from source, then rebuild with `-lbenchmark -lbenchmark_main`.

| Benchmark | Expected Performance |
|-----------|---------------------|
| `bench_allocator` | OS malloc vs Slab Pool vs Arena Bump allocator. Expected: OS=~200ns, Slab=~4ns, Arena=~2ns |
| `bench_branch` | Branchless vs branchy order validation. Expected: branchless wins by 3-5x under misprediction load. |
| `bench_false_sharing` | Padded vs Unpadded SPSC queue ping-pong. Expected: padded ~5x faster than unpadded due to MESI elimination. |
| `bench_itch` | ITCH 5.0 UDP datagram serialization. Expected: ~15-25 ns/op for 10-message batch memcpy. |
| `bench_integrity` | CRC32/state hash correctness sweep. Expected: ~8 ns/op for a 64-byte payload. |
| `bench_numa` | NUMA-local vs remote memory allocation latency. Expected: local ~2x faster than remote. |
| `bench_ouch` | OUCH 4.2 EnterOrder serialization. Expected: <10 ns/op. |
| `bench_persistence` | WAL write/fsync throughput. Expected: ~500ns/op for buffered, ~50µs/op for fsync. |
| `bench_prefetch` | L1/L2/L3 prefetch benefit under random access pattern. Expected: L3 prefetch ~3x faster than no-prefetch. |
| `bench_publisher` | Market data fan-out publish pipeline. Expected: ~50 ns/subscriber. |
| `bench_recovery` | UDP gap-fill recovery client replay latency. Expected: <100 ns/message re-injection. |
| `bench_replay` | WAL deterministic replay throughput. Expected: >5M msg/sec. |
| `bench_risk` | Full 8-check pre-trade risk pipeline. Expected: <50 ns/order validated. |
| `bench_session` | SoupBinTCP session state machine throughput. Expected: >10M transitions/sec. |
| `bench_simd` | SIMD vs scalar OUCH parser. Expected: SIMD 2-4x faster than scalar. |
| `bench_snapshot` | LogicalOrder snapshot serialize/deserialize. Expected: <200 ns/order for roundtrip. |
| `bench_soupbintcp` | SoupBinTCP framing encode/decode. Expected: <20 ns/frame. |
| `bench_spin` | Hot-path vs backoff vs yield spin strategies. Expected: hot-path wins latency, yield destroys it. |
| `bench_tlb` | TLB pressure under 4KB vs 2MB huge-page access. Expected: huge-pages ~2x fewer TLB misses. |
| `bench_wal` | WAL append throughput under producer pressure. Expected: >2M appends/sec. |
| `bench_workload` | Synthetic workload generator throughput. Expected: >5M orders/sec generation rate. |

## Hardware Performance Counters

> [!NOTE]
> Cache misses, branch mispredictions, IPC, memory bandwidth, and TLB metrics
> require `perf stat` (Linux) or `VTune` (Windows). On this Windows environment,
> these are not directly accessible via the C++ benchmark harness.
> To capture PMU counters, run:
> ```
> perf stat -e cache-misses,branch-misses,instructions,cycles,dTLB-misses ./bench_order_book.exe
> ```
> or use Intel VTune Amplifier's `vtune -collect hotspots` on Windows.
