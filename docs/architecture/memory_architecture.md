# Aquila Exchange Engine: Memory Architecture

This document details the rigorous memory management philosophy of the Aquila High-Frequency Trading Engine. The core tenet of this architecture is **Zero-Allocation during live trading**. All dynamic memory allocation (`new`, `malloc`) and OS kernel involvement are strictly relegated to the application initialization phase.

---

## 1. Allocator & Pools
The engine entirely bypasses the standard library allocator. Instead, it utilizes custom **Slab Allocators** acting over massive contiguous **Arenas**.

### Arena
At boot time, the engine claims gigabytes of contiguous RAM from the OS via `mmap`. This block of memory acts as the backing store.

### Slab Allocator
The `SlabAllocator` partitions the Arena into fixed-size slots (slabs), perfectly sized for specific hot-path objects (e.g., `Order`, `ExecutionReport`). 
- **Allocation:** $O(1)$. Pops the next available pointer from a lock-free LIFO (Last-In-First-Out) Free List.
- **Deallocation:** $O(1)$. Pushes the pointer back onto the Free List. LIFO is intentionally chosen to maximize temporal cache locality—recently freed memory remains hot in the L1/L2 cache and is immediately reused for the next inbound order.

## 2. Object Lifetimes & Ownership
Because memory is manually managed via slabs, ownership semantics are explicitly defined by physical boundaries.

### Ownership
- **Order Objects:** Never owned by a generic container. Once allocated, an `Order` is inserted into an **Intrusive Doubly-Linked List** owned by a `PriceLevel` inside the `OrderBook`. The `Order` struct itself contains the `next` and `prev` pointers.
- **Message Payloads:** Owned by the padding of the `SpscQueue` slots. They are overwritten in-place rather than destroyed.

### Lifecycle
```mermaid
flowchart TD
    Start(( )) --> FreeList["FreeList (Engine Boot)"]
    FreeList -->|SlabAllocator.allocate| Active["Active (Order)"]
    Active -->|Insert| IntrusiveList["IntrusiveList (OrderBook)"]
    IntrusiveList -->|Order Filled| Executed["Executed"]
    IntrusiveList -->|Order Cancelled| Cancelled["Cancelled"]
    Executed -->|SlabAllocator.deallocate| FreeList
    Cancelled -->|SlabAllocator.deallocate| FreeList
```

## 3. Cache Alignment
Modern CPUs fetch memory in 64-byte chunks (Cache Lines). If a struct crosses a cache line boundary, the CPU must perform two fetches, incurring massive latency.
- Every critical struct in the Aquila engine is explicitly aligned using `alignas(64)`.
- The `SlabAllocator` guarantees that the starting address of every returned pointer is a multiple of 64.

## 4. False Sharing Mitigation
False sharing occurs when two distinct threads modify independent variables that happen to reside on the *same physical cache line*. When Thread A modifies its variable, the CPU invalidates the entire cache line for Thread B, causing catastrophic L3 cache misses ("cache line bouncing").

### Mitigation in `SpscQueue`
The `SpscQueue` is the primary inter-thread communication vehicle. It has a `head` pointer (modified by the Consumer) and a `tail` pointer (modified by the Producer).
To prevent false sharing, the `SpscQueue` aggressively pads these variables with empty byte arrays so they reside on completely separate cache lines.

```mermaid
block-beta
    columns 1
    Title("SpscQueue Cache Line Padding")
    block:L1
        columns 2
        Head["head_idx (8 bytes)"] Pad1["Hardware Interference Padding (56 bytes)"]
    end
    block:L2
        columns 2
        Tail["tail_idx (8 bytes)"] Pad2["Hardware Interference Padding (56 bytes)"]
    end
```

## 5. NUMA Placement
Non-Uniform Memory Access (NUMA) dictates that a CPU accessing memory attached to its local socket is significantly faster than accessing memory across the QPI/Infinity Fabric to a remote socket (~70ns vs ~130ns).

The engine enforces strict **NUMA Affinity**. Using `libnuma` (`numa::allocate_on_node`), the initialization phase ensures that:
1. The `MatchingThread` is pinned to Core X on Socket 0.
2. The `Arena` for the `SlabAllocator` is physically allocated into the RAM banks directly attached to Socket 0.

```mermaid
flowchart LR
    subgraph Socket0["Socket 0 (Fast Access)"]
        Core["Pinned Matching Core"]
        RAM["Local RAM (Arena)"]
        Core -- "~70ns" --> RAM
    end
    subgraph Socket1["Socket 1 (Slow Access)"]
        RemoteRAM["Remote RAM"]
        Core -. "~130ns" .-> RemoteRAM
    end
```

## 6. Huge Pages
Standard OS memory management divides RAM into 4KB pages. An engine requiring 4GB of RAM would need 1,000,000 page table entries. During execution, the CPU's Translation Lookaside Buffer (TLB) caches these virtual-to-physical address mappings. A 4KB page size causes the TLB to rapidly overflow, resulting in expensive "Page Walks" out to main memory.

**Solution:** The engine disables standard paging and requests `MAP_HUGETLB` via `mmap`. By utilizing **1GB Huge Pages**, a 4GB Arena only requires 4 TLB entries. The TLB never overflows, and virtual memory translation overhead is effectively reduced to zero.

## 7. Prefetching
Because the `OrderBook` is a Sparse Page Table mapping to Intrusive Lists, pointer chasing is inevitable. Pointer chasing defeats the CPU's hardware prefetcher.

To combat this, the engine utilizes explicit software prefetching (`__builtin_prefetch(ptr, 0, 3)`). 
While the matching core is processing the execution logic for `Order A`, it issues an asynchronous hardware instruction to prefetch the memory address for `Order B` (the `next` pointer) into the L1 cache. By the time the code loops to evaluate `Order B`, the memory is already physically present in the CPU registers.

## 8. Memory Ordering (C++11 Atomics)
Traditional mutex locks are banned. Even default atomic operations (`std::memory_order_seq_cst`) are avoided, as they issue heavy memory barrier instructions (e.g., `MFENCE` on x86) that stall the CPU pipeline.

Instead, the lock-free data structures (`SpscQueue`) utilize **Acquire/Release Semantics**:
- `std::memory_order_acquire`: Ensures that no reads or writes in the current thread can be reordered *before* this load. Used by the Consumer when reading the `tail`.
- `std::memory_order_release`: Ensures that no reads or writes in the current thread can be reordered *after* this store. Used by the Producer when updating the `tail`.

This provides the exact synchronization required for passing messages across cores without triggering full pipeline flushes.
