# Architecture Decision Records (ADR)
**System:** Aquila High-Frequency Trading Exchange Engine
**Date:** July 25, 2026
**Status:** Approved for Production

---

## ADR 001: Matching Engine Threading Model
**Context:** The matching engine must process inbound orders and execute trades with absolute determinism and sub-microsecond latency.
**Problem:** Traditional multi-threaded state mutation introduces mutex lock contention, context switching overhead, and non-determinism in execution order.
**Constraints:** Order processing must be strictly sequential per instrument to maintain price-time priority. 
**Alternatives considered:** 
- Actor model (Erlang/Akka style): High message passing overhead.
- Fine-grained locking: High cache invalidation penalty and thread contention.
**Decision:** Implement a strictly **Single-Threaded, Event-Driven Matching Core** per instrument. The thread is pinned to an isolated CPU core.
**Consequences:** Zero lock contention. Absolute determinism. Scaling requires sharding by instrument across multiple engine instances rather than scaling vertically within one order book.
**Future considerations:** Implementing CPU core isolation (e.g., `isolcpus`) at the OS level to prevent kernel interrupts from stalling the matching thread.

---

## ADR 002: Order Book Data Structure
**Context:** The engine frequently inserts, modifies, and cancels orders across thousands of price levels.
**Problem:** Standard library containers (`std::map`, `std::list`) cause heap allocations and suffer from terrible cache locality, leading to unpredictable latency spikes.
**Constraints:** `O(1)` order cancellation and `O(1)` limit lookup are required.
**Alternatives considered:** 
- Red-Black Tree (`std::map`): `O(log N)` complexity, high cache-miss rate.
- Hash Maps: Unordered, making best-bid/best-offer iteration slow.
**Decision:** Use a **Pointer-Free Intrusive Doubly-Linked List** mapped over a **Flat Array of Price Levels (Sparse Page Table)**.
**Consequences:** Memory is pre-allocated contiguous blocks. Cache locality is maximized. Cancellations are strictly `O(1)`. Memory usage is higher due to sparse array allocation.
**Future considerations:** Dynamically resizing the sparse page table if tick sizes or price bounds change dramatically during a trading session.

---

## ADR 003: Memory Pool (Slab Allocation)
**Context:** Dynamic memory allocation (`new`/`delete`) during trading hours invokes the OS kernel, causing unacceptable latency variance.
**Problem:** Objects like `Order` and `Execution` must be instantiated millions of times per second.
**Constraints:** Zero runtime allocations on the critical path. Zero false sharing.
**Alternatives considered:** 
- `jemalloc` / `tcmalloc`: Still introduces generic allocator branching and overhead.
- Ring Buffers: Good for transient events, bad for persistent order states with random deletions.
**Decision:** Build a custom **Lock-Free Slab Allocator**. Pre-allocate arena memory at startup. Enforce `alignas(64)` on all objects to match CPU cache lines. Use LIFO free-lists for hot-cache recycling.
**Consequences:** 100% deterministic allocation time. Eliminates false sharing. Requires upfront memory capacity planning.
**Future considerations:** Implement background compaction algorithms to restore sequential spatial locality to the free-list after heavy fragmentation.

---

## ADR 004: Lock-Free Queues (SPSC)
**Context:** The matching core must receive messages from the network gateway and send executions to the publisher.
**Problem:** Standard queues require mutexes. Inter-thread communication must be wait-free.
**Constraints:** Strict Single-Producer Single-Consumer (SPSC) topology.
**Alternatives considered:** 
- MPMC Queues: Over-engineered for our pipeline, introduces CAS (Compare-And-Swap) overhead.
- Boost.Lockfree: Lacks the extreme hardware sympathy (cache-line padding) we require.
**Decision:** Implement a custom **SPSC Ring Buffer**. Queue sizes must be strictly powers of 2 (to replace modulo division with bitwise AND). Use explicit `std::memory_order_acquire` and `release` barriers. Pad head and tail pointers by 64 bytes.
**Consequences:** Communication is sub-nanosecond. Eliminates cache-line ping-ponging (false sharing) between producer and consumer cores.
**Future considerations:** Polling the queues using `_mm_pause()` to prevent aggressive power throttling by the CPU during idle periods.

---

## ADR 005: Write-Ahead Logging (WAL)
**Context:** Every state mutation must be persisted for disaster recovery before acknowledgement.
**Problem:** Synchronous disk I/O takes milliseconds, which is fatal to HFT latency.
**Constraints:** Must persist data reliably without blocking the matching thread.
**Alternatives considered:** 
- Synchronous `fsync()`: Unacceptably slow.
- Memory-mapped files (mmap): OS page fault handling can introduce microsecond jitter.
**Decision:** Use an **Asynchronous Lock-Free Background Logger**. The matching thread pushes binary events to an SPSC queue. A dedicated background thread writes in 64KB user-space buffered blocks using direct OS syscalls (`fdatasync`/`pwrite`).
**Consequences:** The critical path remains fully CPU-bound. Disk I/O is completely masked. A total power failure could result in the loss of un-flushed in-flight messages (accepted trade-off vs latency).
**Future considerations:** Upgrading hardware to NVMe with SPDK (Storage Performance Development Kit) to bypass the Linux kernel entirely.

---

## ADR 006: Snapshotting Architecture
**Context:** Recovering a system from a WAL at the end of a long trading day could take minutes.
**Problem:** We need rapid intraday recovery (under 10 seconds).
**Constraints:** Snapshots must perfectly represent a specific sequence number in the WAL.
**Alternatives considered:** 
- JSON/XML serialization: Too slow to serialize/deserialize, bloated storage.
- SQL Database: Completely incompatible with low latency.
**Decision:** Use **Memory-Mapped Binary Dumps (Zero-Copy Serialization)**. The order book state is written to disk as a raw binary blob representing the exact memory layout, tagged with the latest WAL sequence number.
**Consequences:** Recovery involves a simple `mmap()` back into RAM, completing in milliseconds. Structures cannot contain pointers (must use indices) for binary dumps to be portable.
**Future considerations:** Dual-engine hot-standby architectures to eliminate the need for snapshot-based cold restarts entirely.

---

## ADR 007: Replay and Determinism
**Context:** For auditing, regression testing, and recovery, the exchange state must be reproducible.
**Problem:** Asynchronous events (timers, network packet arrival) cause state divergence.
**Constraints:** Replaying the exact same WAL must yield the exact same order book state and outbound messages.
**Alternatives considered:** 
- Checkpointing all memory constantly: Too heavy.
**Decision:** Enforce a **Deterministic State Machine**. The engine is strictly driven by the WAL sequence of events. All timestamps are extracted from the inbound gateway sequence, not from `std::chrono::now()` inside the matching core.
**Consequences:** 100% byte-for-byte reproducibility of exchange behavior in offline environments. Simplifies debugging vastly.
**Future considerations:** Developing visual time-travel debuggers for Quant Devs to step backward through the WAL state.

---

## ADR 008: Research Platform & Bindings
**Context:** Quants and researchers need to analyze the order book state in Python.
**Problem:** Python is inherently slow and bridging C++ to Python typically involves heavy string parsing or JSON serialization.
**Constraints:** Must provide Python access without compromising the C++ engine's latency.
**Alternatives considered:** 
- REST API / WebSockets: Introduces network and serialization latency.
- SWIG: Outdated, difficult to manage complex C++20 semantics.
**Decision:** Use **PyBind11 with Zero-Copy `memoryview` buffers**. Expose the underlying C++ sparse arrays directly to Python's NumPy ecosystem without copying the memory.
**Consequences:** Quants achieve near-C++ analysis speeds in Python. The Python garbage collector does not interfere with the C++ memory lifecycle.
**Future considerations:** Compiling the C++ engine as a static library specifically optimized for Jupyter Notebook kernels.

---

## ADR 009: Benchmarking Framework
**Context:** We must continuously verify that new commits do not introduce nanosecond-scale regressions.
**Problem:** Manual `rdtsc` loops are error-prone and fail to account for CPU frequency scaling, cache warmups, and statistical variance.
**Constraints:** Benchmarks must be fully automated and statistically rigorous.
**Alternatives considered:** 
- Custom timestamping: Lacks statistical outlier rejection.
- Catch2 Benchmarks: Less sophisticated than dedicated perf tools.
**Decision:** Integrate **Google Benchmark** for microbenchmarks. Wrap it in a custom CTest harness (`benchmarks/CMakeLists.txt` and `tests/CMakeLists.txt`) to run continuously in CI.
**Consequences:** Standardized, repeatable metrics (e.g., allocations/ns). Forces engineers to write microbenchmarks for every lock-free data structure.
**Future considerations:** Emitting benchmark results directly to a Time-Series Database (e.g., InfluxDB) to track latency drift over months.

---

## ADR 010: NUMA Architecture
**Context:** Dual-socket CPU systems have non-uniform memory access. Fetching memory from a remote socket takes roughly 2x longer (e.g., ~130ns vs ~70ns).
**Problem:** The OS scheduler can transparently move threads or allocate memory on the wrong socket.
**Constraints:** The engine must enforce strict physical locality.
**Alternatives considered:** 
- Relying on OS `numad` (auto-balancing): Too unpredictable for HFT.
**Decision:** Explicitly integrate **`libnuma`**. Enforce thread affinity (`pthread_setaffinity_np`) to specific cores, and allocate all slabs/arenas on the exact same NUMA node using `numa::allocate_on_node`.
**Consequences:** Guarantees L3 cache efficiency. Code becomes heavily tied to the specific hardware topology of the deployment servers.
**Future considerations:** Developing a topology-discovery boot sequence that auto-configures the engine to the optimal socket based on NIC PCIe lane attachment.

---

## ADR 011: Huge Pages
**Context:** HFT engines require large contiguous memory blocks (GBs of RAM).
**Problem:** Standard 4KB memory pages cause the CPU's Translation Lookaside Buffer (TLB) to thrash, resulting in costly page walks.
**Constraints:** Minimize TLB misses on memory accesses.
**Alternatives considered:** 
- Transparent Huge Pages (THP): The OS dynamically merges pages in the background, causing massive latency spikes (the "THP defrag stall").
**Decision:** Disable THP. Explicitly request **1GB or 2MB Huge Pages (`MAP_HUGETLB`)** via `mmap` when initializing the Arena and Slab allocators at boot time.
**Consequences:** Virtual-to-physical memory translation overhead is practically eliminated. Requires OS-level boot parameter configuration (`hugepagesz=1G`).
**Future considerations:** Pre-faulting all huge pages via `mlockall()` during initialization so the OS never swaps the memory.

---

## ADR 012: SIMD Utilization
**Context:** Ingress network gateways must parse and validate gigabytes of market data per second.
**Problem:** Byte-by-byte scalar parsing consumes excessive CPU cycles.
**Constraints:** Must process wire protocols (like SoupBinTCP framing) at line rate.
**Alternatives considered:** 
- Scalar bitwise shifting: Standard, but underutilizes modern ALU pipelines.
- FPGA hardware parsing: Excellent, but requires complex hardware toolchains and longer deployment cycles.
**Decision:** Employ **AVX2 / SSE4.2 Intrinsics** for specific hot paths (e.g., CRC32 checksum validation, ASCII-to-integer conversion).
**Consequences:** Significant throughput improvements. Code becomes highly architecture-specific (`-march=native` requirement). 
**Future considerations:** Migrating to AVX-512 for even wider vectorization if thermal throttling constraints on the deployment CPUs can be managed.

---

## ADR 013: Exchange Protocols
**Context:** Clients and market data consumers require a protocol to communicate with the engine.
**Problem:** Standard protocols like FIX (Financial Information eXchange) are text-based, verbose, and computationally expensive to parse.
**Constraints:** Protocols must prioritize bandwidth density and parse speed.
**Alternatives considered:** 
- FIX 4.4 / 5.0: Universally supported, but slow.
- SBE (Simple Binary Encoding): Fast, but requires complex schema generation.
**Decision:** Adopt **Strict Native Binary Protocols** modeled after NASDAQ (SoupBinTCP for sessions, OUCH 4.2 for order entry, ITCH 5.0 for market data).
**Consequences:** Messages map perfectly to C++ `structs` (`alignas(1)`, `pragma pack`). Parsing is essentially a `reinterpret_cast`. Clients must implement bespoke handlers.
**Future considerations:** Implementing a secondary, decoupled FIX Gateway for slower algorithmic trading clients that don't support OUCH.

---

## ADR 014: Testing Framework
**Context:** The system requires thousands of tests (unit, integration, chaos) running continuously.
**Problem:** Heavyweight testing frameworks like GoogleTest utilize dynamic allocations, virtual function tables, and complex macros which obscure hot-path behavior and can introduce testing artifacts.
**Constraints:** Tests must run natively, accurately reflecting production memory constraints.
**Alternatives considered:** 
- GoogleTest / Catch2: Excellent features, but high overhead.
**Decision:** Transitioned to **Native Zero-Overhead Assertions**. The testing ecosystem uses strict C++ `assert()` within `main()` loops, ensuring the compiled test binaries operate exactly like the production binaries without hidden framework overhead.
**Consequences:** Lost some UI sugar (pretty printing, auto-discovery). Gained absolute confidence that test execution perfectly mirrors production execution.
**Future considerations:** Building a lightweight, zero-allocation custom assertion macro that outputs to `stderr` without throwing exceptions.

---

## ADR 015: Performance Measurement
**Context:** We cannot optimize what we cannot measure.
**Problem:** `std::chrono` relies on OS clocks (e.g., `clock_gettime`), which require syscalls or VDSO reads, taking ~15-20ns (unacceptable when the whole transaction takes 300ns).
**Constraints:** Measurement overhead must be < 2ns.
**Alternatives considered:** 
- OS perf tools (`perf stat`): Good for external macro analysis, bad for inline code metrics.
**Decision:** Rely entirely on **Hardware Timestamp Counters (`rdtsc`)** for inline latency tracking and **Hardware Performance Monitoring Units (PMUs)** for cache-miss and branch misprediction counting. Aggregate results in wait-free **HDR Histograms**.
**Consequences:** Extremely granular visibility into nanosecond-scale jitter. `rdtsc` requires calibration against the CPU's base clock frequency.
**Future considerations:** Automating the calibration of `rdtsc` across varying Intel/AMD architectures dynamically at boot.

---

## ADR 016: Dashboard Architecture
**Context:** Engineering and trading desks require visual telemetry of engine health and performance.
**Problem:** Running a live web server (e.g., Flask, Express) on the exchange servers introduces network interrupts, memory overhead, and security vectors.
**Constraints:** Dashboard generation must not impact the deterministic nature of the C++ engine.
**Alternatives considered:** 
- Prometheus/Grafana: Excellent, but the scraping mechanism can introduce micro-bursts of CPU usage on the host.
**Decision:** Utilize an **Offline Static Generation Pipeline**. The engine dumps wait-free telemetry out to `.csv` or binary formats. A disconnected Python script (`dashboard.py`, `report_generator.py`) periodically processes these files and generates static HTML dashboards.
**Consequences:** Zero runtime impact on the C++ process. Data is inherently slightly delayed (not real-time streaming).
**Future considerations:** Utilizing a dedicated telemetry network card (e.g., a secondary PCIe NIC) to stream UDP metrics out of the host entirely bypassing the trading CPU cores.
