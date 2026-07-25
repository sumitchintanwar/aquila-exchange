# High-Performance Exchange Engine
## Engineering Roadmap

---

# Vision

This project aims to build a production-inspired ultra-low-latency exchange engine that demonstrates the engineering principles used in modern High Frequency Trading (HFT) systems.

The objective is **not** simply to create an order matching engine.

> [!TIP]
> **STATUS: PRODUCTION READY (Phase 7 Completed)**
> The engine has successfully achieved strict OUCH 4.2 / ITCH 5.0 protocol compliance, deterministic WAL recovery, zero-allocation matching, and a fully rigorous C++20 test suite (Fuzzing, Differential, Property Tests). See `README.md` for the modern architecture.

Instead, the goal is to build a complete research platform that explores:

- Deterministic matching
- Hardware-aware optimization
- Lock-free programming
- Cache-efficient data structures
- Low-latency networking
- Performance engineering
- Exchange reliability
- Deterministic replay
- Scientific benchmarking

The project prioritizes:

1. Correctness
2. Determinism
3. Measurement
4. Optimization
5. Reliability
6. Exchange Infrastructure
7. Research Tooling

Every optimization introduced into the system must be measurable, reproducible, and documented.

---

# Engineering Principles

The project follows several core principles.

## Correctness before Performance

No optimization is acceptable if it compromises correctness.

## Measure before Optimizing

Performance changes must be supported by benchmark data and hardware performance counters.

## Deterministic Execution

Given identical input, the engine must always produce identical output.

## Zero Allocation on the Hot Path

The matching engine must perform no heap allocations while processing orders.

## Cache-Friendly Design

Data structures should maximize cache locality and minimize pointer chasing.

## Hardware Awareness

The implementation should consider:

- CPU caches
- NUMA
- TLB behavior
- Memory ordering
- Branch prediction
- SIMD
- False sharing

## Reproducibility

Every benchmark should be reproducible using the supplied benchmark suite.

---

# Project Phases

---

# Phase 1 — Correctness & Core Architecture

## Goals

Build a production-quality core matching engine with mathematically correct behavior.

## Networking

- TCP stream framing
- Circular receive buffer
- Partial packet handling
- Multiple messages per receive
- Backpressure handling
- Binary message parsing
- Sequence numbers
- Checksums

## Order Book

- Remove modulo-based price indexing
- O(1) insert
- O(1) cancel
- O(1) matching
- Intrusive FIFO queues
- Cache-friendly price level storage
- Configurable capacity

## Validation

- Bounds checking
- Malformed packet detection
- Invalid symbol detection
- Duplicate order detection
- Order sanity checks

## Deliverables

- Correct TCP parser
- Production-grade order book
- Robust gateway
- Fully validated request pipeline

---

# Phase 2 — Verification & Determinism

## Testing

- Unit tests
- Integration tests
- Property testing
- Differential testing
- Fuzz testing
- Stress testing
- Soak testing

## Determinism

- Replay engine
- Replay verification
- State hashing
- Deterministic output validation

## Formal Invariants

Examples:

- FIFO preserved
- Quantity conservation
- No orphan orders
- Best bid/ask correctness
- Order book consistency

---

# Phase 3 — Performance Engineering

## Benchmark Framework

Develop a benchmark suite capable of measuring:

- Throughput
- Tick-to-trade latency
- Matching latency
- Gateway latency
- End-to-end latency
- Warm cache performance
- Cold cache performance

## Performance Metrics

Collect:

- P50
- P90
- P95
- P99
- P99.9
- Maximum latency

## Hardware Counters

Integrate Linux perf to measure:

- CPU cycles
- Instructions
- IPC
- L1 misses
- L2 misses
- LLC misses
- Branch misses
- TLB misses
- Context switches
- CPU migrations

## Profiling

Generate:

- Flame graphs
- Call graphs
- Hot path analysis

## Continuous Benchmarking

GitHub Actions should:

- Execute benchmarks
- Detect regressions
- Publish reports

---

# Phase 4 — Hardware Optimization

## CPU

- Busy spinning
- Adaptive spin loops
- _mm_pause()
- Branch prediction hints
- Branchless algorithms
- Software prefetching
- SIMD parsing

## Memory

- Huge pages
- NUMA-aware allocation
- Arena allocator
- Slab allocator
- Object recycling

## Cache

- False sharing elimination
- Cache alignment
- Cache-aware layout
- Contiguous storage

---

# Phase 5 — Reliability & Recovery

## Persistence

- Write Ahead Log
- Binary WAL
- Snapshots
- Incremental snapshots

## Recovery

- Crash recovery
- Replay from WAL
- Integrity verification
- Checksums

---

# Phase 6 — Exchange Infrastructure

## Client Protocol

Implement:

- OUCH-inspired order protocol
- SoupBinTCP session layer

Features:

- Authentication
- Session management
- Heartbeats
- Rate limiting

## Market Data

Implement:

- ITCH-inspired feed
- Snapshot feed
- Incremental updates
- Gap detection
- Recovery requests
- MTU-aware batching

## Risk

Implement:

- Fat finger protection
- Position limits
- Self-trade prevention
- Maximum order size
- Maximum notional

---

# Phase 7 — Research Platform

## Simulation

Build:

- Synthetic workload generator
- Exchange simulator
- Market replay
- PCAP replay
- Fault injection
- Latency injection

## Visualization

Develop:

- Live dashboards
- Latency explorer
- Throughput explorer
- Cache statistics
- CPU statistics

## Reporting

Automatically generate:

- CSV reports
- Markdown reports
- HTML reports
- Benchmark comparisons

---

# Documentation

Maintain dedicated engineering documentation covering:

- Architecture
- Networking
- Memory model
- Lock-free structures
- Benchmark methodology
- Recovery
- Performance optimization
- Design decisions
- Lessons learned

---

# Success Criteria

The project will be considered complete when it satisfies the following:

- Deterministic matching
- Zero allocations on the hot path
- Fully reproducible benchmarks
- Continuous performance regression testing
- Scientific performance measurements
- Hardware-aware optimizations
- Crash recovery via WAL
- Standards-inspired exchange protocols
- Comprehensive engineering documentation

---

# Guiding Philosophy

This project emphasizes engineering rigor over marketing claims.

Every optimization must satisfy the following workflow:

1. Establish a baseline.
2. Form a performance hypothesis.
3. Implement exactly one optimization.
4. Benchmark the change.
5. Analyze hardware performance counters.
6. Accept or reject the optimization based on evidence.
7. Document the results.

Performance without correctness is meaningless.

Optimization without measurement is guesswork.

The objective is to build an exchange engine whose behavior is deterministic, measurable, reproducible, and explainable.