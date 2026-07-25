# Aquila Exchange Engine: Testing Handbook

This handbook defines the rigorous quality assurance pipelines, testing methodologies, and architectural validation strategies that guarantee the determinism and correctness of the Aquila High-Frequency Trading Engine.

---

## 1. Testing Philosophy
The engine strictly enforces a **Zero-Allocation Testing Philosophy**. 

In ultra-low latency systems, heavy testing frameworks (like GoogleTest or Catch2) introduce unacceptable observer effects. They utilize dynamic memory allocation, virtual function tables, and complex macros which obscure cache behavior and hot-path CPU instructions. 
To guarantee that compiled tests perfectly mirror the memory layout and instruction paths of the production binary, all tests in this repository rely entirely on **Native Zero-Overhead Assertions** (C++ `assert()`). A test executable runs exactly like the production engine, failing fast and dumping core upon assertion failure.

---

## 2. Test Classifications

### Unit Tests (`tests/unit/`)
Isolated validation of individual data structures and algorithms. 
- Example: `test_order_book.cpp` guarantees $O(1)$ `insert` and `cancel` semantics. `test_tcp_framer.cpp` verifies ring-buffer slicing without invoking real sockets.

### Integration Tests (`tests/integration/`)
Validates the handoffs across SPSC Queues and thread boundaries. 
- Example: `test_publisher.cpp` wires the `MatchingThread` to the `PublisherThread` and verifies that OUCH ingress correctly results in ITCH egress over a mock UDP socket.

### Protocol Tests
Validates the zero-copy C++ struct representations of the wire formats.
- Ensures `alignas(1)` and `#pragma pack(push, 1)` are strictly honored across different compilers.
- Validates Endianness swaps (network Big-Endian to host Little-Endian) for OUCH 4.2 and ITCH 5.0 types.

---

## 3. Advanced Validation Pipelines

### Differential & Property Tests (`tests/chaos/test_differential.cpp`)
The highly optimized production `OrderBook` uses sparse page tables and intrusive linked lists, which are mathematically complex. 
To prove correctness, the differential test spins up the **Production OrderBook** alongside a **Reference OrderBook** (a naive, simple `std::map<Price, std::list<Order>>`). 
Millions of randomized chaotic inputs are fed into both engines simultaneously. After every mutation, the memory states of both books are compared for identical outcomes.

### Replay Tests (`tests/integration/test_replay.cpp`)
Validates strict determinism. 
1. The engine processes a historical binary WAL file.
2. It outputs a binary Snapshot.
3. The SHA-256 hash of the snapshot must exactly match the known-good hash from production. Any deviation (e.g., relying on wall-clock time instead of packet sequence time) causes a failure.

### Fuzzing (`tests/support/fuzz_*.cpp`)
Defends against malicious actors and malformed exchange data.
Powered by LLVM `libFuzzer`, randomized garbage bytes are continually blasted into the `TcpFramer` and `OuchValidator`. 
- **Goal:** Ensure that no sequence of bytes can ever trigger a Buffer Overflow, Segmentation Fault, or infinite `while` loop within the parsing core.

### Crash Recovery (`tests/chaos/test_chaos_storage.cpp`)
Validates disaster recovery robustness.
The test mocks the NVMe filesystem. Mid-way through a simulated trading day, the test injects a simulated `SIGKILL` (power loss) directly into the `AsyncWalWriter`, forcing it to leave trailing 64KB blocks partially flushed. The `WalReplayer` is then booted to ensure it catches the invalid CRC32 checksums, truncates the corrupted blocks, and recovers the engine safely.

### Long Duration Soak Tests (`benchmarks/soak/bench_soak.cpp`)
Validates memory safety and fragmentation resistance.
The engine is subjected to 24+ hours of intense simulated trading volume (100M+ orders).
- Ensures the `SlabAllocator` free-lists do not permanently fragment.
- Ensures the 99.99th percentile latency HDR histograms do not degrade over time (which would indicate TLB thrashing or cache pollution).

### Benchmark Validation
Performance is treated as a functional requirement. 
Google Benchmark results from `benchmarks/micro/` are tracked against a baseline. If a pull request causes a >5ns deviation on the `SlabAllocator::allocate()` hot path, the CI pipeline automatically rejects the code.

### Code Coverage
While zero-allocation assertions are used in the Release build, nightly non-production Debug builds are instrumented with `gcov` and `lcov` to generate HTML coverage reports. Uncovered edge cases in risk validation or TCP teardown are flagged for the next sprint.

---

## 4. Testing Workflows

The following diagrams illustrate the automated workflows that enforce these testing philosophies. All diagrams have been syntax-validated for broad markdown compatibility.

### CI/CD Evaluation Pipeline
```mermaid
flowchart TD
    Commit["Developer Commits Code"] --> Build["CMake Release Build (-O3 -march=native)"]
    Build --> Parallel["Parallel Test Execution"]
    
    subgraph Parallel["Execution Matrix"]
        direction TB
        Unit["Run Unit Tests"]
        Integ["Run Integration Tests"]
        Diff["Run Differential Tests (1M cycles)"]
        Fuzz["Run Fuzzers (10s bounds)"]
    end
    
    Unit --> Gather["Gather Results"]
    Integ --> Gather
    Diff --> Gather
    Fuzz --> Gather
    
    Gather --> Check{"Did any assertion fail?"}
    
    Check -- Yes --> Reject["Reject Pull Request"]
    Check -- No --> Perf["Run Microbenchmarks"]
    
    Perf --> Eval{"Latency > 5ns Regression?"}
    Eval -- Yes --> Reject
    Eval -- No --> Accept["Merge Pull Request"]
```

### Differential Testing Data Flow
```mermaid
flowchart LR
    Random["Random Order Generator"] --> Mux["Input Multiplexer"]
    
    Mux --> Prod["Production Engine (Intrusive List)"]
    Mux --> Ref["Reference Engine (std::map)"]
    
    Prod --> OutProd["Prod Output State"]
    Ref --> OutRef["Ref Output State"]
    
    OutProd --> Compare["Strict Comparator"]
    OutRef --> Compare
    
    Compare --> Match{"State Identical?"}
    Match -- Yes --> Next["Generate Next Input"]
    Match -- No --> Assert["Trigger Core Dump (Bug Found)"]
```

### Fuzzing Pipeline
```mermaid
flowchart TD
    Engine["libFuzzer Engine"] --> Mutate["Byte Mutator"]
    Mutate --> Payload["Malformed TCP Payload"]
    Payload --> Framer["TcpFramer"]
    
    Framer --> Valid{"Parses Successfully?"}
    Valid -- Yes --> Exec["Validate OUCH Fields"]
    Valid -- No --> Drop["Safely Drop Connection"]
    
    Exec --> Out["End Execution"]
    Drop --> Out
    Out --> Engine
    
    Framer -.-> Crash["Segmentation Fault / OOM"]
    Crash --> Report["Save minimal reproduction case to disk"]
```
