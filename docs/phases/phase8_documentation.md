# Design Document: Engineering Documentation & Knowledge Base (Phase 8)

**Status:** DRAFT
**Author:** Principal Software Engineer, Core Architecture
**Audience:** All Engineering Staff, Onboarding Developers

## 1. Executive Summary

In a complex systems engineering environment, undocumented code is technical debt that compounds at an exponential rate. The intricacies of cache-line padding, memory ordering, and hardware-specific compiler flags are not self-documenting.

This document defines the strict requirements for technical documentation, architectural decision records (ADRs), and the internal knowledge base required to maintain a production-grade HFT system.

---

## 2. Architectural Decision Records (ADRs)

Every significant design choice must be codified in an ADR. We do not just document *what* we built; we document *why* we built it, and crucially, *what alternatives were rejected*.

### 2.1 ADR Format Requirements
*   **Title:** Clear, specific subject (e.g., "ADR-015: Direct Array Indexing for Price Levels").
*   **Context:** The technical problem and the performance constraints (e.g., "std::map traversal causes L3 cache misses...").
*   **Decision:** The chosen architecture (e.g., "Flat array indexing with 64-byte padding").
*   **Alternatives Considered:**
    *   *Robin Hood Hash Map:* Rejected due to periodic rehashing latency spikes.
    *   *Radix Tree:* Rejected due to unnecessary pointer chasing for dense equities books.
*   **Consequences (Tradeoffs):** "High memory footprint for sparse books, but guarantees bounded O(1) lookups."

---

## 3. Subsystem Specifications

Each major subsystem must have a living Markdown document in the repository that details its memory layout, algorithms, and invariants.

### 3.1 Memory Architecture (`memory_architecture.md`)
*   **Must include:** Ascii diagrams of memory pools, slab allocators, and arena configurations.
*   **Must define:** NUMA topology mappings (which thread allocates from which node).
*   **Must document:** Justifications for all `alignas(64)` and `__attribute__((packed))` declarations.

### 3.2 Order Book Design (`order_book_design.md`)
*   **Must include:** UML or sequence diagrams detailing the state transitions for `Insert`, `Cancel`, `Modify`, and `Match`.
*   **Must define:** The formal invariants the data structure guarantees (e.g., "No crossed book").
*   **Must document:** The algorithmic complexity (Big-O) of every operation.

### 3.3 Protocol Specifications (`binary_protocol.md`)
*   **Must include:** Byte-for-byte layout tables for all custom binary protocols (OUCH/ITCH variants).
*   **Must define:** Endianness (Little Endian vs Network Byte Order), padding, and alignment requirements.
*   **Must document:** The zero-copy casting strategies used to parse these packets safely.

---

## 4. Code-Level Documentation Standard

We do not write comments that explain *what* the code is doing (the code should be readable). We write comments that explain the *micro-architectural implications* of the code.

### 4.1 Acceptable vs. Unacceptable Comments

**Unacceptable (Redundant):**
```cpp
// Check if the order is a buy order
if (order.side == SIDE_BUY) { ... }
```

**Acceptable (Mechanical Sympathy):**
```cpp
// Use a bitwise AND instead of modulo for the ring buffer wrap.
// Requires capacity to be a power of 2. Saves ~12 cycles per enqueue
// compared to integer division.
uint32_t index = seq_num & (CAPACITY - 1);
```

**Acceptable (Compiler Hints):**
```cpp
// GCC 12 sometimes fails to inline this heavily used lookup.
// Forced inline to avoid the call overhead and allow loop unrolling
// in the matching phase.
__attribute__((always_inline)) inline PriceLevel* get_level(...) { ... }
```

---

## 5. The Performance Log

We maintain a living `performance_log.md` in the root of the repository.

### 5.1 Content Requirements
Every time a PR is merged that significantly impacts performance (positively or negatively), an entry is added:
*   **Date & PR Link.**
*   **Description:** "Swapped spin-lock yield to `_mm_pause()`."
*   **Metric Impact:** "-4% p99 latency in cold-cache benchmark. +2% IPC."
*   **Hardware Context:** "Tested on Intel Sapphire Rapids."

This log serves as a historical record of our optimization journey and prevents future developers from accidentally reverting hard-won micro-optimizations.
