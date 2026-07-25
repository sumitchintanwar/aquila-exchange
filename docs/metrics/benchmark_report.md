# HFT Exchange Engine — Benchmark Report

**Generated:** 2026-07-25 21:11:18  
**Platform:** Windows x86-64, GCC -O3 -march=native  
**Standalone Benchmarks Run:** 3  
**Google Benchmark Harnesses (require libbenchmark):** 22  
**Total Metrics Captured:** 9  
**Regressions:** 0 | **Warnings:** 0 | **OK:** 9

## Executive Summary

| Status | Count |
|--------|-------|
| 🔴 REGRESSION | 0 |
| 🟡 WARN       | 0 |
| 🟢 OK         | 9 |
| 🔵 NEW (no baseline) | 0 |

## Regression Rankings (Severity Order)

**No regressions detected.** ✅

## Full Benchmark Results

| Status | Benchmark | Metric | Category | Value | Baseline | Delta |
|--------|-----------|--------|----------|-------|----------|-------|
| 🟢 OK | `bench_order_book` | `order_book.insert_avg_ns` | Latency | **5.958** ns/op | 10.50 | -43.3% |
| 🟢 OK | `bench_order_book` | `order_book.cancel_avg_ns` | Latency | **6.330** ns/op | 9.50 | -33.4% |
| 🟢 OK | `bench_simulator` | `simulator.avg_latency_ns` | Latency | **8.995** ns/op | 8.50 | +5.8% |
| 🟢 OK | `bench_simulator` | `simulator.throughput_mops` | Throughput | **111.178** M_Ops/sec | 120.00 | -7.4% |
| 🟢 OK | `bench_validator` | `validator.client_validation_ns` | Latency | **0.541** ns/op | 0.50 | +8.2% |
| 🟢 OK | `bench_validator` | `validator.qty_price_validation_ns` | Latency | **1.236** ns/op | 0.90 | +37.3% |
| 🟢 OK | `bench_validator` | `validator.symbol_binary_search_ns` | Latency | **13.842** ns/op | 12.50 | +10.7% |
| 🟢 OK | `bench_validator` | `validator.duplicate_order_id_ns` | Latency | **2.182** ns/op | 2.50 | -12.7% |
| 🟢 OK | `bench_validator` | `validator.combined_validation_ns` | Latency | **2.806** ns/op | 4.50 | -37.6% |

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
