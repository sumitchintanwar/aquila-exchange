# Design Document: Hardware Optimization & Mechanical Sympathy (Phase 4)

**Status:** DRAFT
**Author:** Principal Software Engineer, Performance Architecture
**Audience:** Senior Systems Engineers, Quantitative Developers

## 1. Executive Summary

In High-Frequency Trading (HFT), the software is inextricably linked to the hardware. A microsecond of latency is an eternity (approx. 3,000 CPU cycles at 3GHz). This document outlines the extreme hardware-specific optimizations applied to the matching engine, specifically targeting modern Intel x86_64 architectures (e.g., Ice Lake/Sapphire Rapids), though many principles apply to AMD Zen architectures.

We optimize across three primary vectors:
1.  **CPU Pipeline & Instruction Cache:** Keeping the execution units fed, minimizing branch mispredictions, and eliminating pipeline stalls.
2.  **Memory Hierarchy (Cache):** Keeping data in L1/L2 caches and aggressively preventing false sharing.
3.  **Kernel/OS Interference:** Removing the OS from the critical path.

---

## 2. Core Pinning & Topology

We cannot rely on the Linux CPU scheduler. Thread migrations cause catastrophic L1/L2 cache invalidations.

### 2.1 CPU Isolation
The host OS must be booted with the `isolcpus` kernel parameter. For a 32-core machine, we might reserve cores 0-3 for the OS and interrupts, and isolated cores 4-31 for the trading application.

```bash
# GRUB configuration
GRUB_CMDLINE_LINUX_DEFAULT="... isolcpus=4-31 nohz_full=4-31 rcu_nocbs=4-31"
```
*   `nohz_full`: Disables the scheduling-clock tick on isolated cores, preventing jitter.
*   `rcu_nocbs`: Moves Read-Copy-Update (RCU) callbacks off the isolated cores.

### 2.2 Thread Affinity
Threads are programmatically pinned at startup using `pthread_setaffinity_np` or `sched_setaffinity`.

### 2.3 Interrupt Routing (IRQ Affinity)
All hardware interrupts (especially from NICs) are explicitly routed away from the isolated cores using `smp_affinity`. If a NIC interrupt fires on the matching engine core, it causes a context switch, eviction of L1 cache, and a massive tail latency spike (10us+).

---

## 3. Memory Architecture & Cache Optimization

The most expensive operation in the matching engine is a main memory access (DRAM).

| Memory Level | Latency (Approx) | Mitigation Strategy |
| :--- | :--- | :--- |
| L1 Cache | 1-2 ns | Align critical hot-path data. |
| L2 Cache | 3-5 ns | Keep working set small. |
| L3 (LLC) Cache | 15-20 ns | Prefetching, avoid cross-core sharing. |
| Local DRAM | 60-100 ns | NUMA-aware allocation, Huge Pages. |
| Remote DRAM | 120-150 ns | Strictly avoid (QPI/UPI overhead). |

### 3.1 Transparent Huge Pages (THP) vs. Explicit Huge Pages
The Translation Lookaside Buffer (TLB) caches virtual-to-physical address mappings. A TLB miss forces a page table walk (highly expensive). Standard pages are 4KB. For an engine using gigabytes of memory, TLB misses are frequent.

**Design Decision:** We use explicitly allocated 2MB or 1GB Huge Pages (via `mmap` with `MAP_HUGETLB`), not THP. THP relies on a kernel daemon (`khugepaged`) that aggressively scans memory and causes unpredictable stalls (jitter) during compaction.

```cpp
void* allocate_huge(size_t size) {
    void* ptr = mmap(NULL, size, PROT_READ | PROT_WRITE, 
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB, -1, 0);
    if (ptr == MAP_FAILED) {
        throw std::runtime_error("Failed to allocate huge pages. Check vm.nr_hugepages.");
    }
    return ptr;
}
```

### 3.2 False Sharing Elimination
False sharing occurs when two independent variables reside on the same 64-byte cache line, and two different cores modify them. Even though they don't share data, the hardware cache coherency protocol (e.g., MESI) forces the entire cache line to be invalidated and bounced between L1 caches.

**Solution:** Explicit alignment and padding.

```cpp
// BAD: Producer and Consumer share a cache line
struct BadQueueStats {
    uint64_t enqueues; // Core 4 modifies this
    uint64_t dequeues; // Core 5 modifies this
}; // Size: 16 bytes. Fits in one cache line.

// GOOD: Cache line isolation
struct GoodQueueStats {
    alignas(64) uint64_t enqueues;
    alignas(64) uint64_t dequeues;
}; // Size: 128 bytes. Spans two cache lines.
```

### 3.3 Cache-Line Bounding
Data structures in the critical path (like `PriceLevel` and `Order`) are designed to strictly fit within, or align to, 64-byte boundaries to minimize the number of cache lines fetched per operation.

---

## 4. CPU Pipeline & Instruction Level Parallelism (ILP)

### 4.1 Branch Prediction Hints
Modern CPUs aggressively speculate on branches. A mispredicted branch flushes the instruction pipeline, costing 15-20 cycles.

We use `[[likely]]` and `[[unlikely]]` to guide the compiler's code layout. The compiler will place the "likely" block immediately following the branch instruction, maximizing instruction cache (i-cache) density.

```cpp
void process_message(const Message* msg) {
    // 99.9% of messages are valid.
    if (unlikely(msg->checksum_invalid())) {
        handle_error();
        return;
    }
    // ... hot path ...
}
```

### 4.2 Branchless Programming
Where possible, we eliminate branches entirely using bitwise operations or `CMOV` (Conditional Move).

**Example: Finding the minimum of two quantities (e.g., during matching).**
```cpp
// Traditional (Has a hidden branch, though compilers often optimize it)
uint32_t qty = (a < b) ? a : b;

// Branchless (Guaranteed to avoid branch misprediction)
// Note: Relying on the compiler to generate `cmov` is generally sufficient 
// with -O3, but checking the assembly is mandatory.
```

### 4.3 The `_mm_pause()` Instruction
When a thread is busy-waiting (spinning) on a lock-free queue, it consumes massive amounts of power, generates heat (potentially causing thermal throttling), and can monopolize execution resources on hyper-threaded cores.

**Design Decision:** We use the SSE2 `_mm_pause()` instruction (or `__builtin_ia32_pause()`) in spin loops.

```cpp
while (queue.empty()) {
    _mm_pause(); // Hints to CPU that this is a spin loop.
}
```
**Why?**
1.  **Pipeline Flush Avoidance:** It prevents memory order violations that cause costly pipeline flushes when the spin condition finally evaluates to true.
2.  **Hyper-Threading:** It yields ALUs to the sibling hyper-thread (though we usually disable HT in production).
3.  **Power:** It reduces core power consumption slightly during idle loops.

### 4.4 Software Prefetching
We use `__builtin_prefetch()` cautiously. Hardware prefetchers are extremely good at detecting sequential array access. Software prefetching is only used for non-linear pointer chasing where we *know* the address well in advance of needing it.

```cpp
// Example: If we know the Order ID to cancel, we can prefetch the Order struct
// while we do some other validation logic.
Order* order = &order_pool[extract_index(order_id)];
__builtin_prefetch(order, 1, 3); // Intent to Write (1), High Temporal Locality (3)

// ... do 20-30 cycles of other work ...

// Now access the order (hopefully it's in L1 cache)
order->status = CANCELED;
```

---

## 5. Benchmarking & Verification

Optimizations at this level are often counter-intuitive. A change that reduces instruction count might cause a cache line conflict that doubles the latency.

### 5.1 Verification Rule
**No optimization is merged without empirical proof via `perf`.**

We track:
*   `L1-dcache-load-misses`
*   `LLC-load-misses` (Last Level Cache)
*   `branch-misses`
*   `instructions` / `cycles` (IPC - Instructions Per Cycle). We aim for an IPC > 2.0.

### 5.2 Micro-architectural Profiling
We utilize Top-Down Microarchitecture Analysis (TMA) via tools like Intel VTune or `perf stat --topdown` to identify if the engine is:
*   **Front-end bound:** (Instruction fetch/decode issues - needs smaller code footprint).
*   **Back-end bound:** (Waiting on memory - needs cache optimization).
*   **Retiring:** (Healthy - effectively executing instructions).
