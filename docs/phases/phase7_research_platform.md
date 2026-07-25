# Design Document: Research & Simulation Platform (Phase 7)

**Status:** DRAFT
**Author:** Principal Software Engineer, Quant Infrastructure
**Audience:** Quantitative Researchers, Strategy Developers, Systems Engineers

## 1. Executive Summary

A world-class matching engine is useless without the ability to rigorously backtest strategies and simulate market dynamics. The Research Platform provides the critical infrastructure for quantitative researchers to develop, test, and validate trading algorithms against realistic, deterministic market conditions.

This document outlines the architecture for high-fidelity market simulation, synthetic workload generation, and the telemetry visualization pipelines required to operate at scale.

---

## 2. High-Fidelity Simulation Architecture

Testing trading strategies requires recreating the exact state of the market at any historical microsecond. The simulator must be cycle-accurate and perfectly deterministic.

### 2.1 The Simulator Core
The Simulator wraps the exact same Core Matching Engine (Phase 1) used in production. We do not maintain a separate "mock" engine.

*   **Virtual Time:** The Simulator completely decouples the engine from the system clock (`CLOCK_REALTIME`). Time is advanced strictly by the timestamps embedded in the historical data feed.
*   **Zero-Overhead Interception:** Network ingress and egress are replaced by in-memory SPSC queues. The Gateway is bypassed entirely; historical ITCH/OUCH messages are injected directly into the Sequencer.

### 2.2 Replay Modes
1.  **Passive Replay (Level 2/3 Data):** Replaying historical ITCH logs to reconstruct the order book. Useful for calculating historical alpha and slippage.
2.  **Interactive Simulation:** The Simulator processes historical data *and* accepts orders from a simulated trading strategy. The engine matches the strategy's orders against the historical book.
    *   *Challenge:* When a strategy's simulated order interacts with historical liquidity, it alters the future state of the book. We implement heuristics (e.g., pessimistic fill assumptions) to account for market impact.

---

## 3. Synthetic Workload Generation

To stress-test the engine's capacity and evaluate hardware optimizations, we need to generate extreme, realistic load that exceeds historical peaks.

### 3.1 The Traffic Generator
A highly optimized, multi-threaded C++ daemon capable of generating millions of OUCH messages per second.

**Configurable Models:**
*   **Poisson Arrival Processes:** Simulating random, uncorrelated order arrivals to test baseline latency variance.
*   **Hawkes Processes (Self-Exciting):** Simulating market microstructure bursts, where a single large trade triggers a cascade of subsequent orders (realistic volatility).
*   **Order Book Imbalance Models:** Generating traffic that intentionally skews the book heavily to one side to stress the matching depth algorithms.

### 3.2 Latency Injection & Network Emulation
Real-world networks are hostile. The Traffic Generator can simulate:
*   **Jitter:** Applying a log-normal distribution to inter-packet arrival times.
*   **Packet Loss & Microbursts:** Intentionally dropping or reordering TCP segments to test the Gateway's SoupBinTCP recovery mechanisms.
*   **Asymmetric Latency:** Simulating scenarios where the return path (execution report) is delayed relative to the market data feed.

---

## 4. Telemetry Visualization & Analysis

Researchers and systems engineers need real-time and post-mortem visibility into the engine's behavior.

### 4.1 Live Dashboards (Grafana / Prometheus)
While the core engine uses lock-free ring buffers (Phase 3) for telemetry, a background thread exports aggregated metrics to a time-series database.

**Critical Panels:**
*   **p50, p90, p99, p99.9 Latency (Tick-to-Trade):** The heartbeat of the system.
*   **Queue Depth:** Monitoring the SPSC ring buffers between Gateway -> Sequencer -> Match Engine. Sustained depth > 0 indicates backpressure.
*   **Throughput (Msgs/Sec):** Add, Modify, Cancel, and Execute rates broken down by symbol.
*   **Hardware Metrics:** IPC (Instructions Per Cycle), LLC (Last Level Cache) miss rates, and CPU frequency (verifying turbo states).

### 4.2 The Replay Visualizer (GUI)
A highly specialized, internal UI tool built (e.g., using React or ImGui) for microsecond-level debugging.

*   **Scrubbing:** Allows developers to load a PCAP or WAL file and "scrub" back and forth through time, observing the order book state visually at any sequence number.
*   **Causality Tracking:** Click an execution to trace the exact incoming order, the resting order it matched against, and the resulting ITCH messages.

### 4.3 Data Lake Integration
All historical PCAPs, WALs, and performance benchmark results are ingested into a data lake (e.g., ClickHouse or AWS S3 + Athena) for longitudinal analysis.
*   *Use Case:* "Show me the distribution of queue-jumping success rates on TSLA when the spread is 1 tick, over the last 6 months."
