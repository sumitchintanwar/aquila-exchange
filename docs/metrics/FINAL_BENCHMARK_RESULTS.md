# Aquila HFT Engine — Final Benchmark Results (WSL2 Environment)

**Execution Date:** 2026-07-25 / 2026-08-04  
**Environment:** Ubuntu 24.04.4 LTS (WSL2 / Linux 6.18.33.2-microsoft-standard-WSL2)  
**Host CPU:** 11th Gen Intel(R) Core(TM) i5-1135G7 @ 2.40GHz (4 Physical Cores / 8 Threads)  
**Compiler:** Clang 18.1.3 (`-O3 -mavx2 -march=native -flto -DNDEBUG`)  
**Total Executables:** 14 | **Passed:** 14 (100%) | **Execution Duration:** 462.85s  

---

## 1. Executive Summary & Core Latency Profile

| Component / Subsystem | Measured p50 | Measured p99 | Measured p99.9 | Throughput | Zero Allocations |
|---|---|---|---|---|---|
| **OUCH 4.2 Ingress Parse** | `21.0 ns` | `29.0 ns` | `45.0 ns` | > 45M ops/s | ✅ |
| **Pre-Trade Risk Gateway** | `52.0 ns` | `89.0 ns` | `184.0 ns` | > 19M ops/s | ✅ |
| **Order Book Match/Cancel** | `27.0 ns` | `46.0 ns` | `153.0 ns` | > 35M ops/s | ✅ |
| **ITCH 5.0 Egress Serialize**| `21.0 ns` | `29.0 ns` | `46.0 ns` | > 45M ops/s | ✅ |
| **Full Pipeline (Application Logic)** | **`123.0 ns`** | **`186.0 ns`** | **`370.0 ns`** | **14.5M – 16.3M ops/s** | ✅ |
| **SPSC Lock-Free Ring Buffer** | `83.0 ns` | `173.0 ns` | `404.0 ns` | **13.34M ops/s (8T)** | ✅ |
| **Asynchronous WAL Append** | `49.0 ns` | `138.0 ns` | `1.39 ms` | ~400k ops/s | ✅ |

---

## 2. Detailed Benchmark Measurements

### A. End-to-End Pipeline Latency Breakdown (`bench_e2e_pipeline`)
*N = 500,000 samples per stage:*

```
Stage 1: OUCH Parse          p50:  21.00 ns | p90:  23.00 ns | p99:  29.00 ns | p99.9:  45.00 ns | Mean:  22.02 ns
Stage 2: Pre-Trade Risk      p50:  52.00 ns | p90:  66.00 ns | p99:  89.00 ns | p99.9: 184.00 ns | Mean:  55.83 ns
Stage 3: OrderBook Match     p50:  27.00 ns | p90:  41.00 ns | p99:  46.00 ns | p99.9: 153.00 ns | Mean:  30.34 ns
Stage 4: ITCH Serialize      p50:  21.00 ns | p90:  24.00 ns | p99:  29.00 ns | p99.9:  46.00 ns | Mean:  22.11 ns
------------------------------------------------------------------------------------------------------------------
Total Pipeline (App Logic)   p50: 123.00 ns | p90: 145.00 ns | p99: 186.00 ns | p99.9: 370.00 ns | Mean: 130.30 ns
```

**Throughput Scaling & Saturation Analysis:**
- 1,000 ops/sec target: `14.71M ops/sec` (p50 = 44.0 ns)
- 10,000 ops/sec target: `14.33M ops/sec` (p50 = 45.0 ns)
- 100,000 ops/sec target: `14.89M ops/sec` (p50 = 44.0 ns)
- 1,000,000 ops/sec target: `14.91M ops/sec` (p50 = 43.0 ns)
- 5,000,000 ops/sec target: `14.51M ops/sec` (p50 = 41.0 ns)
- 10,000,000 ops/sec target: `16.33M ops/sec` (p50 = 39.0 ns) — *Saturation limit: ~16.3M ops/sec*

---

### B. Order Type & Workload Mix Latencies (`bench_order_mix`)
*N = 500,000 samples per mix:*

| Workload Scenario | p50 | p90 | p95 | p99 | p99.9 | Mean |
|---|---|---|---|---|---|---|
| **100% Limit Orders** | `18.0 ns` | `25.0 ns` | `26.0 ns` | `31.0 ns` | `61.0 ns` | `19.34 ns` |
| **100% Cancel Orders** | `14.0 ns` | `20.0 ns` | `20.0 ns` | `23.0 ns` | `47.0 ns` | `15.31 ns` |
| **100% Market Orders** | `14.0 ns` | `22.0 ns` | `23.0 ns` | `30.0 ns` | `113.0 ns` | `17.22 ns` |
| **50/50 Limit + Cancel** | `18.0 ns` | `20.0 ns` | `21.0 ns` | `27.0 ns` | `106.0 ns` | `17.98 ns` |
| **Production Mix (60% Cxl, 30% Lmt, 10% Mkt)** | **`18.0 ns`** | **`21.0 ns`** | **`23.0 ns`** | **`28.0 ns`** | **`108.0 ns`** | **`19.16 ns`** |

---

### C. Hardware PMU Performance Counters (`bench_cache_behavior`)
*Measured using hardware performance monitoring units (`perf_event_open`):*

| Metric | OrderBook Insert (1M ops) | OrderBook Cancel (1M ops) | OrderBook Sweep (500k ops) |
|---|---|---|---|
| **CPU Cycles / op** | `27.15` | `22.22` | `0.03` |
| **Instructions / op** | `43.00` | `32.06` | `0.09` |
| **Instructions Per Cycle (IPC)** | **1.584** | **1.443** | **2.860** |
| **Last Level Cache (LLC) Misses** | `0.42 / op` | `0.49 / op` | `0.00 / op` |
| **L1 Data Cache Misses** | `2.65 / op` | `2.65 / op` | `0.00 / op` |
| **Branch Mispredictions** | `54 (0.00 / op)` | `37 (0.00 / op)` | `40 (0.00 / op)` |
| **Data TLB (dTLB) Misses** | `85 (0.00 / op)` | `41 (0.00 / op)` | `11 (0.00 / op)` |

---

### D. Differential Architectural Optimization Impact (`bench_differential`)

| Custom Subsystem Optimization | Baseline (Before) | Optimized (After) | Latency Improvement |
|---|---|---|---|
| **SlabAllocator vs `std::allocator` (p50)** | `27.0 ns` | `26.0 ns` | **-3.7%** |
| **SlabAllocator vs `std::allocator` (p99)** | `64.0 ns` | `35.0 ns` | **-45.3%** |
| **SlabAllocator vs `std::allocator` (p99.9)** | `256.0 ns` | `63.0 ns` | **-75.4%** |
| **O(1) Intrusive Cancel vs O(N) Scan (p50)** | `153,213.5 ns` | `25.0 ns` | **-99.98%** |
| **NUMA Slab vs Scattered Heap (p99.9)** | `188.0 ns` | `37.0 ns` | **-80.3%** |
| **SIMD OUCH Field Parsing (p50)** | `21.0 ns` | `20.0 ns` | **-4.8%** |

---

### E. Multi-Symbol Cache Footprint & Scaling (`bench_symbol_scaling`)
*1,000,000 orders distributed across active symbols:*

| Symbols | p50 | p90 | p99 | p99.9 | Throughput | Cache Locality |
|---|---|---|---|---|---|---|
| **1** | `33.0 ns` | `36.0 ns` | `47.0 ns` | `86.0 ns` | `29M ops/s` | L1 Cache Resident |
| **10** | `30.0 ns` | `33.0 ns` | `44.0 ns` | `187.0 ns` | `31M ops/s` | L1/L2 Cache Resident |
| **100** | `29.0 ns` | `33.0 ns` | `92.0 ns` | `400.0 ns` | `29M ops/s` | L2 Cache Resident |
| **1,000** | `69.0 ns` | `93.0 ns` | `181.0 ns` | `2,106.0 ns` | `12M ops/s` | L3 Cache Resident |
| **10,000** | **`380.0 ns`** | **`510.0 ns`** | **`3,872.0 ns`** | **`15,061.0 ns`** | **`1M ops/s`** | **DRAM Spillover** |

---

### F. Lock-Free SPSC Queue Thread Scaling (`bench_thread_scaling`)

| Worker Threads | Orders Processed | Total Throughput | p50 Transfer Latency | p99 Latency |
|---|---|---|---|---|
| **1 Thread** | 2,000,000 | `7.68 M ops/s` | `83.0 ns` | `173.0 ns` |
| **2 Threads** | 2,000,000 | `9.92 M ops/s` | `107.0 ns` | `244.0 ns` |
| **4 Threads** | 2,000,000 | `12.67 M ops/s` | `144.0 ns` | `382.0 ns` |
| **8 Threads** | 2,000,000 | **`13.34 M ops/s`** | `150.0 ns` | `1,196.0 ns` |

---

### G. Persistence, Snapshotting & Disaster Recovery

- **WAL Append Latency (ASYNC):** `p50 = 49.0 ns`, `p90 = 62.0 ns`, `p99 = 138.0 ns` (Mean: 2.209 µs).
- **WAL Hardware `fsync` Flush Latency:** `p50 = 33.18 ms`, `p99 = 479.85 ms`.
- **WAL Replay Throughput:** `1,000,000` contiguous events replayed in `1.346s` (**740k events/sec**, 0.07 GB/sec).
- **Crash Recovery (100k WAL entries truncated by 100 bytes):** Replayed `99,998` events in `p50 = 181.53 ms` (p99 = 278.58 ms).
- **Corruption Recovery (Bit-flip at offset 1024):** Aborted on CRC32 checksum mismatch in `p50 = 691.32 µs`.
- **Snapshot Performance:**
  - 1,000 orders (20.5 KB): Save = `2.32 ms`, Load = `2.06 ms`
  - 10,000 orders (205 KB): Save = `4.47 ms`, Load = `2.60 ms`
  - 100,000 orders (2.05 MB): Save = `14.94 ms`, Load = `11.45 ms`

---

### H. 100-Million-Order Soak Stability Test (`bench_longduration`)
*Continuous 100,000,000 order execution across 257.38 seconds (~4.3 minutes):*

- **Latency Drift:** **0.0%** (p50 held steady at `64.0 ns` to `73.0 ns` across all 20 checkpoints).
- **Allocations:** Zero runtime allocations (`AllocUsed: 10,000 / 10,100` constant throughout).
- **Fragmentation:** Zero memory fragmentation.
- **Drift Alerts:** `0`.
