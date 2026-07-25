# Aquila Exchange Engine: Complete Developer Guide

Welcome to the Aquila High-Frequency Trading Exchange Engine. This guide serves as the definitive onboarding manual for Quantitative Developers and Software Engineers. 

Our engine is a zero-allocation, nanosecond-scale, deterministic matching core written in C++20. Extreme mechanical sympathy is required to contribute successfully.

---

## 1. Architecture Overview

At a high level, the system operates as a strict pipeline: Ingress Bytes $\rightarrow$ Zero-Copy Parsing $\rightarrow$ Lock-Free Queue $\rightarrow$ Matching $\rightarrow$ Lock-Free Queue $\rightarrow$ Egress Broadcast.

```mermaid
flowchart LR
    TCP["TCP Client Socket"] --> Framer["TcpFramer / OuchValidator"]
    Framer --> InQueue["SpscQueue (Ingress)"]
    InQueue --> Core["MatchingThread (OrderBook)"]
    
    Core --> OutQueue["SpscQueue (Egress)"]
    Core --> WALQueue["SpscQueue (WAL)"]
    
    OutQueue --> Pub["ITCH Publisher"]
    Pub --> UDP["UDP Multicast Socket"]
    
    WALQueue --> Writer["AsyncWalWriter"]
    Writer --> Disk["NVMe Storage"]
```
*(All components operate in isolated domains without mutexes or dynamic allocation).*

---

## 2. Repository Tour

Following the structural refactor, the repository is strictly compartmentalized:

- **`include/hft/`**: The header-only core logic.
  - `matcher/`: The `OrderBook` and core execution algorithms.
  - `net/`: Session management, TCP framing, and lock-free SPSC Queues.
  - `storage/`: Write-Ahead Log (WAL) and memory-mapped Snapshotting.
  - `protocol/`: Wire-format C++ structs for OUCH 4.2 and ITCH 5.0.
  - `risk/`: Pre-trade bloom filters and rate limiters.
  - `diagnostics/`: `rdtsc` timing loops and hardware performance counters.
  - `simulator/`: Workload generators for benchmark soak testing.
  - `utils/`: `SlabAllocator`, bitwise utilities, and topological macros.
- **`benchmarks/`**: Google Benchmark microbenchmarks and long-duration soak tests.
- **`tests/`**: Native zero-overhead `assert()` based unit, integration, and chaos tests.
- **`docs/architecture/`**: Exhaustive architectural decisions, memory topologies, and performance reports.
- **`python/`**: PyBind11 bindings for research workflows.

---

## 3. Getting Started

### Build
The engine utilizes a modern CMake build system and requires a compiler supporting **C++20** (GCC 12+ or Clang 15+).

```bash
mkdir build && cd build
# For Production (Aggressive Optimization, -O3, LTO)
cmake -DCMAKE_BUILD_TYPE=Release ..
make -j$(nproc)

# For Debugging (ASan, UBSan, -O0)
cmake -DCMAKE_BUILD_TYPE=Debug ..
make -j$(nproc)
```

### Run
The primary exchange executable must be run with specific privileges to support OS-level pinning and Huge Pages.
```bash
# Requires root for isolcpus affinity and mlockall
sudo ./exchange_main --config ../config/production.ini
```

### Debug
Because traditional synchronization is absent, multi-threaded GDB debugging can be erratic due to wait-free polling.
- **GDB:** Ensure you compile in `Debug` mode. Optimized `Release` builds omit frame pointers and aggressively inline functions, making stack traces illegible.
- **Core Dumps:** Our testing philosophy relies heavily on `assert()`. When an assertion fails, the engine generates a core dump. Use `gdb ./test_executable core` to inspect the exact memory state at failure.

---

## 4. Development Workflows

### Benchmark
We measure performance degradation in nanoseconds. You **must** run benchmarks before submitting a PR.
```bash
cd build/benchmarks/micro
./bench_orderbook
./bench_allocator
```
*Note: Microbenchmarks should only be trusted when executed on the target hardware with Hyper-threading disabled and CPU frequency scaling locked.*

### Replay
To debug historical issues without relying on live TCP connections, use the `ReplayEngine`.
```bash
./test_replay --wal /path/to/historical_wal.bin --snapshot /path/to/start_of_day.bin
```
The Replay Engine deterministically steps through the WAL, allowing you to perfectly recreate a bug offline.

### Experiments
To A/B test a new algorithm safely:
1. Spin up a Shadow Engine using your experimental branch.
2. Configure your Network Switch to Port-Mirror production TCP ingress via UDP Multicast.
3. The Shadow Engine consumes the Multicast stream but **drops all Egress packets**, preventing it from talking back to clients.
4. Compare internal HDR Histograms to production.

### Dashboard & Telemetry
Do not print to `stdout` in the hot path. Instead, use the `diagnostics` subsystem to populate wait-free HDR Histograms. A background Python script (`scripts/report_generator.py`) parses these CSV dumps into static HTML dashboards.

### Research Workflow
Quant Devs utilize our **PyBind11** integration to load the Engine's internal states directly into Python.

```mermaid
flowchart TD
    Arena["C++ Memory Arena"] --> Slab["SlabAllocator Sparse Arrays"]
    Slab --> PyBind["PyBind11 memoryview (Zero Copy)"]
    PyBind --> NumPy["NumPy Ndarray"]
    NumPy --> Pandas["Jupyter / Pandas Analysis"]
```

---

## 5. Protocols

You do not need to parse strings or JSON.
- **SoupBinTCP:** The logical session layer. Handles logins and heartbeats.
- **OUCH 4.2:** The binary ingress protocol. Maps 1:1 to C++ `structs` (`alignas(1)`).
- **ITCH 5.0:** The binary egress multicast protocol.

When working with network packets, always remember to convert Endianness. The wire is **Big-Endian** (Network order), while x86 CPUs are **Little-Endian** (Host order). Use `ntohs()` and `ntohl()`.

---

## 6. Contribution Guide

### Review Process
1. Create a feature branch.
2. Ensure **100% of unit tests pass** natively (`ctest`).
3. Ensure **Google Benchmark results deviate by < 5ns** from the `main` branch.
4. Two senior engineers must approve the architecture.

### Coding Standards
We operate in an embedded-systems mindset. Violating these rules will result in immediate PR rejection.
1. **Zero Allocation on Hot Paths:** The words `new`, `delete`, `malloc`, `free`, and standard library containers (`std::string`, `std::map`, `std::vector`) are **strictly prohibited** during live trading execution. Use `SlabAllocator`.
2. **No Mutexes:** `std::mutex` and `std::condition_variable` are banned. Use `SpscQueue`.
3. **Explicit Memory Ordering:** Do not use default `seq_cst` atomics. Use `std::memory_order_acquire` and `std::memory_order_release`.
4. **Cache Alignment:** Any struct shared between threads must explicitly declare `alignas(64)` and implement 56-byte hardware interference padding to prevent false sharing.
5. **No Virtual Functions:** Polymorphism in the hot path destroys branch prediction and introduces vtable lookup overhead. Use CRTP (Curiously Recurring Template Pattern) if polymorphism is absolutely required.

---

*For detailed subsystem analyses, refer to the [Engineering Subsystem Reference](engineering_subsystem_reference.md) and the [Memory Architecture Documentation](memory_architecture.md).*
