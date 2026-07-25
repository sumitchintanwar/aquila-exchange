# Aquila Exchange Engine: Subsystem Engineering Reference

This document provides publication-quality engineering documentation for the core subsystems of the Aquila High-Frequency Trading Exchange Engine.

---

## 1. Matcher Subsystem

### Purpose
To execute limit and market orders with absolute deterministic precision and strict price-time priority at sub-microsecond latencies.

### Responsibilities
- Maintain the authoritative state of the L2/L3 order book.
- Detect crossed books and trigger execution sequences.
- Manage order modifications and cancellations natively without dynamic allocation.

### Interfaces
- `core::matcher::OrderBook`: Core data structure for price levels and order lists.
- `core::matcher::MatchingThread`: Event loop and entry point for the matching core.

### Data flow
1. **Ingress:** Consumes parsed `Order` structs from the `Ingress SPSC Queue`.
2. **Mutation:** Modifies the intrusive doubly-linked list of the `OrderBook`.
3. **Egress:** Emits `ExecutionReport` or `OrderAccepted` messages to the `Egress SPSC Queue` and `WAL Queue`.

### Lifecycle
Initialized at startup with pre-allocated Slab/Arena pools $\rightarrow$ Reconstructs state from the latest Snapshot and WAL $\rightarrow$ Transitions to Active Matching $\rightarrow$ Triggers End-of-Day Snapshot $\rightarrow$ Shuts down safely.

### Failure modes
- **Allocator Exhaustion:** Pre-allocated `SlabAllocator` capacity exceeded during unprecedented volatility. (System halts and alerts).
- **Sequence Gap:** The matching engine detects a gap in inbound sequence numbers. (Triggers immediate halt to prevent non-deterministic state).

### Performance characteristics
- **Latency:** ~50-80 nanoseconds for `O(1)` order insertion or cancellation.
- **Cache Locality:** Highly optimized via a Sparse Page Table mapping for price levels.

### Thread model
Strictly **Single-Threaded**. The `MatchingThread` is bound via `pthread_setaffinity_np` to an isolated CPU core. It operates entirely without mutexes or atomic CAS (Compare-And-Swap) instructions on the critical path.

### Memory ownership
Memory is strictly owned by the `OrderBook`. Individual `Order` objects are borrowed from the `SlabAllocator` and their lifecycles are dictated explicitly by the intrusive linked-list nodes.

### Recovery behavior
Fully deterministic. If the process crashes, the `OrderBook` is reconstructed byte-for-byte by applying the Write-Ahead Log (WAL) onto the latest memory-mapped binary snapshot.

### Testing strategy
Verified through millions of iterations of Chaos Differential Testing against a slow, simplified `std::map`-based reference engine to ensure 100% deterministic parity.

### Future improvements
- Vectorized SIMD order book traversal for massive block trade sweeps.
- Dynamic tick-size reconfiguration without full restarts.

---

## 2. Network & Session Subsystem

### Purpose
To provide line-rate TCP/UDP framing, parsing, and session lifecycle management for inbound client connections and outbound market data.

### Responsibilities
- Handle Epoll/Kqueue networking events.
- Implement SoupBinTCP session state machines (Login, Heartbeat, Logout).
- Route inbound messages to the correct instrument shard.

### Interfaces
- `core::net::TcpFramer`: Non-blocking ring-buffer based TCP stream parser.
- `core::net::SoupBinTcpSession`: State machine for client lifecycle.
- `core::net::SpscQueue`: Lock-free communication boundary.

### Data flow
Raw TCP Bytes $\rightarrow$ `TcpFramer` (Zero-Copy slicing) $\rightarrow$ Protocol Parser (e.g., OUCH) $\rightarrow$ `SpscQueue` (Ingress) $\rightarrow$ Matching Core.

### Lifecycle
Accepts socket connection $\rightarrow$ Validates SoupBinTCP Login $\rightarrow$ Streams data via epoll $\rightarrow$ Detects TCP FIN/RST $\rightarrow$ Cleans up session and recycles the connection object.

### Failure modes
- **Slow Consumers:** A client fails to read from their TCP socket, causing the OS send buffer to fill. (Engine gracefully disconnects the client).
- **Malformed Packets:** Bytes that violate protocol length constraints. (Client is instantly disconnected and logged).

### Performance characteristics
Zero-copy parsing ensures that memory is never allocated for inbound packets. `TcpFramer` parses line-rate 10Gbps streams with `< 200ns` framing overhead.

### Thread model
Multi-threaded Event Loop. Multiple gateway threads handle network I/O, entirely decoupled from the core matching thread via SPSC Queues.

### Memory ownership
Network buffers are pre-allocated at connection time. Parsed messages are written directly into the `SpscQueue` memory slots using placement-new, transferring ownership implicitly to the matching core.

### Recovery behavior
Sessions are stateless relative to the matching engine. Upon crash and recovery, clients must establish new TCP sessions and request missing messages via the Recovery Client.

### Testing strategy
Fuzz testing (libFuzzer) against the `TcpFramer` to ensure malformed, fragmented, or massive byte streams cannot cause buffer overflows or segfaults.

### Future improvements
- Kernel-bypass networking using DPDK or Solarflare OpenOnload to bypass OS interrupts.

---

## 3. Storage & WAL Subsystem

### Purpose
To guarantee the persistence and durability of every state-mutating event with zero latency penalty to the trading path.

### Responsibilities
- Asynchronously write execution and order events to disk.
- Manage memory-mapped snapshots of the `OrderBook`.
- Serve historical data during recovery phases.

### Interfaces
- `core::storage::AsyncWalWriter`: The background logging orchestrator.
- `core::storage::WalReplayer`: The recovery deserialization tool.

### Data flow
Matching Engine $\rightarrow$ `SpscQueue` (WAL Queue) $\rightarrow$ `AsyncWalWriter` $\rightarrow$ 64KB User-Space Buffer $\rightarrow$ `pwrite()` / `fdatasync()` $\rightarrow$ NVMe Disk.

### Lifecycle
Opens `soak_wal.bin` with `O_DIRECT` $\rightarrow$ Continuously polls WAL Queue $\rightarrow$ Flushes buffers upon reaching 64KB or a 10-microsecond timeout $\rightarrow$ Safely closes file descriptors on SIGTERM.

### Failure modes
- **Disk Full / I/O Stall:** The disk cannot keep up, causing the WAL Queue to fill. (Matching engine halts to prevent data loss).
- **Power Loss:** In-flight bytes sitting in the 64KB user-space buffer that haven't triggered `fdatasync` may be lost (acceptable sub-millisecond risk window).

### Performance characteristics
Completely masks disk I/O latency. The background thread can sustain > 2GB/s write throughput on NVMe SSDs without blocking the matching thread for a single nanosecond.

### Thread model
Dedicated background thread pinned to an isolated NUMA node closest to the PCIe NVMe controller.

### Memory ownership
The WAL thread strictly reads from the `SpscQueue`. Once serialized into the 64KB block buffer, the queue slot is released back to the matching engine.

### Recovery behavior
Reads sequentially from the binary WAL on startup. Verifies CRC32 checksums for every block. Corrupted trailing blocks (from a power failure) are truncated safely.

### Testing strategy
Simulated power-loss testing via `ChaosStorage`. Blocks are intentionally corrupted or truncated to verify the `WalReplayer` rejects invalid states.

### Future improvements
- Integration with SPDK (Storage Performance Development Kit) to eliminate the Linux block layer and write directly to NVMe queues.

---

## 4. Protocol Subsystem

### Purpose
To encode and decode specific financial exchange formats with maximal CPU efficiency.

### Responsibilities
- Parse incoming OUCH 4.2 messages.
- Encode outbound ITCH 5.0 multicast messages.
- Ensure strict compliance with NASDAQ specification fields.

### Interfaces
- `core::protocol::OuchValidator`: Validates fields like `shares`, `price`, `display`.
- `core::protocol::ItchSnapshot`: Generates the binary stream for recovery.

### Data flow
Binary `const char*` pointer $\rightarrow$ `reinterpret_cast<const OuchEnterOrder*>` $\rightarrow$ Validation $\rightarrow$ Native `Order` struct.

### Lifecycle
Stateless. Protocol structures act purely as zero-overhead translation layers between the wire format and the engine's internal domain models.

### Failure modes
- **Invalid Field Values:** e.g., Negative prices or unsupported Time-In-Force (TIF) flags. (Message is rejected with a `SystemEvent` prior to entering the matching core).

### Performance characteristics
Parsing complexity is $O(1)$ and takes $< 5ns$, as the structs are mapped directly onto the byte stream using `alignas(1)` and `#pragma pack(push, 1)`.

### Thread model
Executed synchronously within the Network Gateway threads (Ingress) and Market Data threads (Egress).

### Memory ownership
Zero-copy. The protocol layer never copies data; it merely projects C++ structs over the existing TCP/UDP buffers.

### Recovery behavior
N/A (Stateless).

### Testing strategy
Exhaustive unit tests verifying byte-alignment, endianness (network byte order `ntohs`/`htons`), and boundary conditions for every message type.

### Future improvements
- SIMD-accelerated ASCII-to-Integer (atoi) conversions for processing FIX fallback connections.

---

## 5. Pre-Trade Risk Subsystem

### Purpose
To protect the exchange and its participants from erroneous algos ("fat finger" errors) without introducing measurable latency.

### Responsibilities
- Track aggregate exposure and message rates per session.
- Reject orders that exceed predefined maximum price/size bands.
- Enforce trading halts or instrument restrictions.

### Interfaces
- `core::risk::RiskGateway`: The primary entry point for risk checks.
- `core::risk::RiskBloom`: A highly optimized bloom filter for duplicate order ID detection.

### Data flow
Ingress Message $\rightarrow$ `RiskGateway` $\rightarrow$ Checks Bloom Filter / Rate Limits $\rightarrow$ Pass/Reject $\rightarrow$ SPSC Queue.

### Lifecycle
Loads limits from configuration at session start $\rightarrow$ Continuously increments exposure metrics $\rightarrow$ Resets metrics periodically (e.g., rate limits per second).

### Failure modes
- **False Positives in Bloom Filter:** Exceedingly rare, but could result in a valid order being rejected as a duplicate. (Mitigated by precise sizing of the filter array).

### Performance characteristics
Adds $< 25ns$ to the critical path. Highly optimized using bitwise operations and hardware prefetching.

### Thread model
Executes synchronously inside the Network Gateway thread, ensuring invalid orders never pollute the SPSC Queue or wake up the matching engine.

### Memory ownership
Risk profiles and Bloom filters are pre-allocated contiguous arrays owned by the `RiskGateway`.

### Recovery behavior
Risk limits are static, but exposure state is volatile. On crash recovery, exposure state is rebuilt alongside the order book during WAL replay.

### Testing strategy
High-throughput stress tests (`bench_risk.cpp`) ensure that rate limiters and bloom filters maintain $O(1)$ performance even under 10M msg/sec loads.

### Future improvements
- Hardware offloading of risk checks to SmartNICs (FPGA) to drop erroneous packets before they hit the CPU.

---

## 6. Diagnostics & Telemetry Subsystem

### Purpose
To provide granular, nanosecond-level visibility into engine performance and systemic health without impacting the critical path.

### Responsibilities
- Track processing latencies, queue depths, and cache misses.
- Aggregate telemetry into HDR Histograms.
- Emit structured metrics for offline dashboard generation.

### Interfaces
- `core::diagnostics::LatencyTracker`: Uses `rdtsc` for inline profiling.
- `core::diagnostics::PerfCounter`: Interfaces with Linux PMU for hardware counters.

### Data flow
Code execution triggers `rdtsc` $\rightarrow$ Delta is calculated $\rightarrow$ Value pushed to a lock-free HDR Histogram array $\rightarrow$ Background thread flushes to `.csv`.

### Lifecycle
Initializes at boot by calibrating the CPU frequency $\rightarrow$ Passively collects deltas $\rightarrow$ Dumps data periodically $\rightarrow$ Shut down cleanly to preserve last metrics.

### Failure modes
- **CPU Frequency Scaling:** If the CPU throttles down, `rdtsc` calculations become inaccurate. (Mitigated by disabling OS frequency scaling).

### Performance characteristics
Measurement overhead is $< 2ns$. Wait-free histogram insertion ensures the matching core never blocks while recording telemetry.

### Thread model
Data collection is inline (caller's thread). Data flushing and percentile calculations happen asynchronously in a separate maintenance thread.

### Memory ownership
Histograms are fixed-size arrays pre-allocated on initialization.

### Recovery behavior
Telemetry data is ephemeral. On crash, in-flight telemetry is lost.

### Testing strategy
Verified via `bench_integrity.cpp` to ensure the measurement tools themselves do not introduce observer effect latency.

### Future improvements
- Integration with eBPF to trace kernel-level network stack latency alongside the application-level `rdtsc` metrics.
