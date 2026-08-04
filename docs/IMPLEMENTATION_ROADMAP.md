# HFT Exchange Engine: Implementation Roadmap

> [!WARNING]
> **COMPLETED / DEPRECATED**: This foundational roadmap tracks the initial prototyping phases of the engine. The engine has since achieved strict production-readiness, completing all foundational PRs. The architecture is now heavily optimized, multi-threaded, and fully modularized under the `include/hft/` directory. Please refer to `README.md`, `docs/protocols.md`, and `docs/recovery_architecture.md` for current documentation.

This roadmap breaks down the architectural vision into atomic, independently testable Pull Requests (PRs). Dependencies flow top-to-bottom to ensure zero refactoring of downstream components.

---

## PR 1: Foundational Tooling & CI/CD
*   **Goal:** Establish the strict C++20 build environment and benchmarking/testing frameworks.
*   **Files Modified:** `CMakeLists.txt`, `.github/workflows/ci.yml`, `tests/CMakeLists.txt`, `benchmarks/CMakeLists.txt`
*   **Implementation Steps:**
    1. Configure `-O3`, `-march=native`, `-flto`, and Sanitizers in CMake.
    2. Integrate GoogleTest (GTest), GoogleBenchmark, and RapidCheck via `FetchContent`.
    3. Setup basic test and benchmark harnesses.
*   **Tests:** Dummy unit test to verify GTest links correctly.
*   **Benchmarks:** Dummy RDTSC benchmark to ensure framework operates without VDSO overhead.
*   **Documentation:** Update `README.md` with compiler requirements and build instructions.

---

## PR 2: Core Memory Management (Allocators)
*   **Goal:** Implement zero-allocation steady state primitives.
*   **Files Modified:** `include/hft/utils/allocator.hpp`, `tests/unit/test_allocator.cpp`, `benchmarks/micro/bench_allocator.cpp`
*   **Implementation Steps:**
    1. Implement `ArenaAllocator` utilizing `mmap` with `MAP_HUGETLB` (Linux) and `VirtualAlloc` (Windows).
    2. Implement `SlabAllocator` for O(1) fixed-size allocations via a free-list.
*   **Tests:** Assert cache-line alignment (e.g., `% 64 == 0`), handle OOM conditions gracefully.
*   **Benchmarks:** Compare `SlabAllocator::allocate()` against standard `new` and `malloc`.
*   **Documentation:** Create `docs/memory_architecture.md`.

---

## PR 3: Lock-Free IPC (SPSC Queue)
*   **Goal:** Implement a wait-free ring buffer for thread communication to replace `std::mutex`.
*   **Files Modified:** `include/hft/net/spsc_queue.hpp`, `tests/unit/test_spsc.cpp`, `benchmarks/micro/bench_spsc.cpp`
*   **Implementation Steps:**
    1. Define `SPSCRingBuffer` with power-of-2 capacity (for bitwise modulo).
    2. Implement `std::memory_order_release` and `acquire` barriers.
    3. Pad `head` and `tail` with `alignas(64)` to eliminate false sharing.
*   **Tests:** Single-threaded validation; Multi-threaded stress tests verifying data integrity under heavy contention.
*   **Benchmarks:** Measure inter-thread latency and enqueue/dequeue throughput.
*   **Documentation:** Add IPC section to `architecture.md`.

---

## PR 4: O(1) Order Book Data Structures
*   **Goal:** Create cache-aligned, pointer-free (intrusive) structures for price levels and orders.
*   **Files Modified:** `include/hft/matcher/order_book_types.hpp`, `tests/unit/test_order_book_types.cpp`
*   **Implementation Steps:**
    1. Define `alignas(32) Order` with intrusive `next`/`prev` pointers.
    2. Define `alignas(64) PriceLevel` containing head/tail and aggregated volume.
    3. Implement flat-array indexed `OrderBookSide`.
*   **Tests:** Validate intrusive list insertion, removal, and edge cases (head/tail logic).
*   **Benchmarks:** Profile L1 cache miss rates (`perf stat`) when iterating over sequential orders.
*   **Documentation:** Create `docs/order_book_design.md`.

---

## PR 5: Deterministic Matching Engine Core
*   **Goal:** Single-threaded state machine using the core structures.
*   **Files Modified:** `include/hft/matcher/matcher.hpp`, `tests/unit/test_matcher.cpp`
*   **Implementation Steps:**
    1. Implement logic for `ProcessLimitOrder`, `ProcessCancel`, `ProcessModify`.
    2. Wire the `SlabAllocator` to the matcher for order generation.
    3. Hook up SPSC queues for inbound events and outbound trades.
*   **Tests:** RapidCheck property-based testing (asserting "No crossed book", "Quantity conserved").
*   **Benchmarks:** Micro-benchmark measuring raw matching throughput (target > 5M msgs/sec).
*   **Documentation:** ADR for deterministic state transitions.

---

## PR 6: Binary Protocols (OUCH & ITCH Variants)
*   **Goal:** Zero-copy fixed-length binary protocol parsing.
*   **Files Modified:** `protocols/ouch.hpp`, `protocols/itch.hpp`, `tests/test_protocols.cpp`
*   **Implementation Steps:**
    1. Define packed structs (`#pragma pack(push, 1)`) for all message types.
    2. Implement Little-Endian casting mechanisms.
*   **Tests:** Fuzzing tests with malformed payloads; boundary checks.
*   **Benchmarks:** Parsing latency comparison (Binary Cast vs JSON/ASCII).
*   **Documentation:** Create `docs/binary_protocol.md`.

---

## PR 7: The Sequencer & Write-Ahead Log (WAL)
*   **Goal:** Deterministic event ordering and microsecond persistence.
*   **Files Modified:** `engine/sequencer.hpp`, `engine/wal.hpp`, `tests/test_sequencer.cpp`
*   **Implementation Steps:**
    1. Implement `mmap`-backed WAL bypassing page cache where possible.
    2. Sequencer thread tags incoming messages with monotonic sequence and RDTSC timestamp.
*   **Tests:** Disk corruption tests, recovery simulation tests (loading from WAL).
*   **Benchmarks:** I/O latency under heavy load; measure impact on critical path.
*   **Documentation:** Create `docs/recovery_design.md`.

---

## PR 8: Order Entry Gateway & Pre-Trade Risk
*   **Goal:** TCP session management (SoupBinTCP) and inline risk checks.
*   **Files Modified:** `gateway/order_gateway.hpp`, `gateway/risk_engine.hpp`, `tests/test_gateway.cpp`
*   **Implementation Steps:**
    1. Implement lock-free credit checks (CAS loops).
    2. Implement fat-finger price and size limits.
    3. Epoll-based TCP listener forwarding valid OUCH payloads to the Sequencer queue.
*   **Tests:** Rejecting invalid orders, validating credit limit exhaustion.
*   **Benchmarks:** Gateway fast-path latency (socket read to SPSC push).
*   **Documentation:** Update `architecture.md` with Gateway design.

---

## PR 9: Market Data Dissemination
*   **Goal:** Low-overhead UDP multicast publisher for ITCH.
*   **Files Modified:** `gateway/market_data_publisher.hpp`, `tests/test_market_data.cpp`
*   **Implementation Steps:**
    1. Read execution events from Matcher's outbound SPSC queue.
    2. Format as ITCH packets.
    3. Implement MTU batching (combine multiple ITCH messages into one UDP datagram).
*   **Tests:** Packet fragmentation tests, sequence number continuity validation.
*   **Benchmarks:** System call overhead (`sendto`) vs Kernel Bypass (simulated).
*   **Documentation:** Update `networking.md`.

---

## PR 10: Deterministic Replay Engine (DRE)
*   **Goal:** Replay WAL offline to verify state correctness.
*   **Files Modified:** `tools/replay_engine.cpp`, `tests/test_dre.cpp`
*   **Implementation Steps:**
    1. Read WAL into memory.
    2. Feed Matcher directly bypassing Gateway/Sequencer.
    3. Assert generated ITCH output matches a known-good baseline byte-for-byte.
*   **Tests:** End-to-end regression tests using historical WALs.
*   **Benchmarks:** Replay throughput (must be vastly faster than real-time).
*   **Documentation:** Create `docs/developer_tooling.md` (CLI usage).

---

## PR 11: Application Wiring & Thread Pinning (Final Assembly)
*   **Goal:** Wire all components, pin threads, and run as a single process.
*   **Files Modified:** `engine/main.cpp`
*   **Implementation Steps:**
    1. Instantiate Allocators, SPSC queues, Gateway, Sequencer, Matcher, Publisher.
    2. Implement `sched_setaffinity` for core pinning based on config.
    3. Launch thread pipeline.
*   **Tests:** Full End-to-End integration test suite, 24-hour Soak Test.
*   **Benchmarks:** Final Tick-to-Trade latency (Ingress TCP -> Egress UDP).
*   **Documentation:** Finalize hardware topology diagram.
