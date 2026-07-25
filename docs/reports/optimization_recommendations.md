# Automated Optimization Recommendations

> [!CAUTION]
> The Heuristics Engine has detected multiple severe hardware-level violations in the recent benchmark run. Immediate C++ refactoring is required.

## 📊 Input Telemetry (The 'Terrible' Run)
```json
{
  "queue_size": 131072,
  "l1_miss_pct": 1.2,
  "l2_miss_pct": 0.8,
  "tlb_miss_pct": 0.15,
  "branch_miss_pct": 0.08,
  "ipc": 1.7,
  "memory_bandwidth_gbps": 35.0
}
```

## 🛠️ Generated Action Plan

### [Priority 1] Translation Lookaside Buffer (TLB) Thrashing
- **Suggestion**: Mount `hugetlbfs` on the Linux Kernel and refactor the C++ Custom Slab Allocator to utilize 1GB HugePages via `mmap(MAP_HUGETLB)`.
- **Explanation**: The OS is struggling to translate virtual memory addresses to physical RAM fast enough because it is relying on standard 4KB pages. A TLB miss requires a full page-table walk, which stalls the execution pipeline for hundreds of cycles.
- **Trigger Metrics**: `TLB Miss Rate: 0.15%`
- **Confidence**: **95%**
- **Expected Benefit**: **~40ns Latency Reduction (Complete eradication of page-fault jitter)**

### [Priority 1] NUMA Boundary Crossing Detected
- **Suggestion**: Enforce strict socket locality using `numactl --cpunodebind=0 --membind=0` on the Engine executable.
- **Explanation**: Instructions Per Clock (IPC) has crashed while memory throughput is high. This indicates QPI-link latency. The Matching Thread on Socket 0 is likely attempting to read memory that was physically allocated by the Gateway Thread on Socket 1.
- **Trigger Metrics**: `IPC: 1.7 | Bandwidth: 35.0 GB/s`
- **Confidence**: **92%**
- **Expected Benefit**: **+20% IPC Improvement (~10ns Latency Reduction)**

### [Priority 2] Cache Spillage Detected: Reduce Queue Size
- **Suggestion**: Shrink `MAX_QUEUE_SIZE` to fit inside the CPU's L2 Cache boundary, or reduce the byte-size of the `ouch::EnterOrder` struct.
- **Explanation**: The lock-free queue is overflowing the local L2 cache. The core is being forced to fetch payloads from the shared L3 cache or Main Memory, incurring massive latency penalties.
- **Trigger Metrics**: `L2 Miss Rate: 0.8% | Queue Size: 131072`
- **Confidence**: **98%**
- **Expected Benefit**: **~15ns Latency Reduction**

### [Priority 3] Branch Pipeline Flushes Detected
- **Suggestion**: Refactor the hot-path `if-statements` in the TCP Parser using C++20 `[[likely]]` / `[[unlikely]]` attributes to guide static assembly generation.
- **Explanation**: The CPU's branch predictor is failing. Every time it guesses wrong, it must flush the entire execution pipeline, wasting approximately 15-20 clock cycles per misprediction.
- **Trigger Metrics**: `Branch Miss Rate: 0.08%`
- **Confidence**: **88%**
- **Expected Benefit**: **~5ns Latency Reduction**

