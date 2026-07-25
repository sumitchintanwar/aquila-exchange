# Master Architecture Document
**System:** Aquila High-Frequency Trading Exchange Engine
**Version:** 2.0 (Post-Refactoring)
**Date:** July 25, 2026

---

## 1. High-Level Architecture
The Aquila Exchange Engine is designed as a strict, event-driven deterministic state machine. The overarching architectural philosophy relies on **extreme mechanical sympathy**, aggressive decoupling of the hot-path from I/O, and zero-allocation runtime environments. The system operates entirely entirely in user-space, communicating across logical boundaries strictly via lock-free Single-Producer Single-Consumer (SPSC) ring buffers.

## 2. Subsystem Hierarchy
The system employs a layered "Onion" architecture to strictly control dependency graphs and encapsulate the core state machine from network unreliability.

1. **Core Domain (Inner Layer):** `matcher` (Order Book, Price Levels, Matching Execution).
2. **Translation Layer (Middle Layer):** `protocol` (OUCH, ITCH), `risk` (Pre-trade checks, Rate Limits).
3. **Infrastructure Layer (Outer Layer):** `net` (TCP/UDP, Epoll), `storage` (WAL, Snapshots, Recovery).
4. **Foundation (Base Layer):** `utils` (Slab Allocators, Lock-free Queues, NUMA alignment, Hardware Timers).

## 3. Component Responsibilities
- **Network Gateways:** Terminate inbound TCP connections, manage SoupBinTCP session lifecycles, and demultiplex packet streams.
- **Pre-Trade Risk Gateway:** Perform $O(1)$ evaluations on message velocity, duplicate identifiers (via Bloom filters), and price banding before orders reach the matching core.
- **Matching Engine:** Maintain the authoritative L2/L3 order book. Calculate crosses, enforce price-time priority, and generate execution events deterministically.
- **Write-Ahead Logger (WAL):** Persist all state-mutating events to non-volatile storage asynchronously to guarantee disaster recovery without stalling the matching thread.
- **Market Data Publisher:** Translate internal execution structs into binary ITCH 5.0 messages and broadcast via UDP multicast.

## 4. Execution Pipeline
The hot-path execution pipeline is ruthlessly optimized for sub-microsecond latency. It operates as follows:
1. **Ingress Polling:** The Network Gateway continuously polls the OS via epoll.
2. **Zero-Copy Parsing:** Raw byte arrays are instantly cast to protocol structs (OUCH 4.2).
3. **Risk Verification:** The packet passes through the Risk Gateway.
4. **Queue Push:** The valid struct is pushed into the Ingress SPSC Queue.
5. **Matching:** The single-threaded Matcher pops the struct, executes the limit order, and mutates the internal Book.
6. **Queue Pop:** The Matcher pushes the resulting execution to the Egress SPSC Queue and the WAL SPSC Queue simultaneously.
7. **Egress:** The Publisher pops the execution and blasts the ITCH 5.0 packet to the network.

## 5. Data Movement
Data strictly flows in a unidirectional pipeline. There is no shared mutable state, eliminating the need for mutexes. 
- **Ownership Transfer:** Memory is pre-allocated. Inbound packets do not trigger memory allocation; they are mapped over existing network buffers. 
- **Message Passing:** When data moves from the Gateway to the Matcher, it does so by copying the fixed-size struct into the SPSC ring buffer padding. The Matcher consumes it on the other side, transferring logical ownership without allocating heap memory.

## 6. Network Flow
- **Ingress Routing:** TCP connections (SoupBinTCP) are assigned to specific Gateway threads based on instrument sharding. A single Gateway thread can manage thousands of idle connections but routes active order flow directly to the specific instrument's queue.
- **Egress Routing:** Market data is decoupled from specific client TCP sessions. All public executions are dispatched globally via UDP Multicast (ITCH 5.0), ensuring fair and simultaneous data dissemination to all participants.

## 7. Recovery Flow
In the event of a catastrophic process failure or power loss:
1. **Memory-Mapped Snapshot:** Upon restart, the engine first locates the end-of-day binary snapshot. It maps this file directly into RAM, restoring the complete order book instantly.
2. **WAL Catch-Up:** The engine reads the binary WAL file, scanning for the sequence number where the snapshot left off.
3. **State Mutation:** It rapidly applies the subsequent WAL events to the order book.
4. **Session Reconnection:** Once the internal state is caught up to the precise moment of failure, the Network Gateways open TCP listening ports, allowing clients to log back in and request missing messages.

## 8. Replay Flow
The engine boasts a standalone `ReplayEngine` component. Because the Matching Core is 100% deterministic (driven entirely by inbound sequence numbers and oblivious to actual wall-clock time), the engine can be spun up offline. By feeding a historical WAL file into the Replay Engine, developers can recreate the precise state of the exchange for debugging, auditing, or regression testing.

## 9. Benchmarking Flow
Performance degradation is prevented through an automated CI pipeline.
- **Microbenchmarking:** Google Benchmark validates $O(1)$ guarantees on the `SlabAllocator` and `OrderBook` with nanosecond precision during every pull request.
- **Soak Testing:** Simulated high-frequency workloads pound the engine for hours, tracking 99.99th percentile latency jitter (via wait-free HDR Histograms) and ensuring no memory fragmentation occurs over time.
- **Telemetry Export:** Metrics are dumped to `.csv` and processed offline to generate static HTML dashboards, isolating the trading servers from visualization overhead.

## 10. Research Workflow
Quantitative researchers and strategists are provided direct access to the engine's internal state.
- **Zero-Copy PyBind11:** The C++ `OrderBook` arrays (sparse page tables) are exposed natively to Python.
- **NumPy Integration:** Researchers can mount the `memoryview` of the exchange engine directly into NumPy arrays, allowing complex vector math and machine learning models to analyze market microstructure without serialization/deserialization penalties.

## 11. Deployment Topology
The system is explicitly engineered for bare-metal hardware. Virtualization is entirely unsupported.
- **Hardware Profile:** Overclocked Dual-Socket CPUs (e.g., Intel Xeon Scalable or AMD EPYC).
- **NUMA Pinning:** The Matching Thread, Ingress Gateway, and Egress Publisher are pinned via CPU affinity (`isolcpus`) to cores on the *exact same NUMA node* that physically controls the primary PCIe Network Interface Card (NIC).
- **Storage Isolation:** The WAL background thread is pinned to the secondary NUMA node, communicating directly with the PCIe NVMe drives to prevent L3 cache pollution on the primary trading node.
- **Memory Topography:** The OS is configured with `hugepagesz=1G`. The engine allocates its multi-gigabyte Arenas directly into these Huge Pages at boot, effectively eliminating Translation Lookaside Buffer (TLB) misses during live trading.
