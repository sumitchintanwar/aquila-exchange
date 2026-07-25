# Aquila Exchange Engine: Architecture Diagrams

This document contains a comprehensive suite of architecture diagrams directly derived from the C++20 implementation of the Aquila Exchange Engine. All diagrams strictly reflect the structural refactoring into `include/hft/{matcher, net, protocol, storage, risk, diagnostics, simulator, utils}`.

*(Note: Where the implementation is logical rather than physically present—such as a CI pipeline script—it is explicitly marked as ambiguous).*

---

## 1. System Architecture (Component Diagram)
A high-level view of the decoupled subsystems communicating via `SpscQueue`.

```mermaid
flowchart TD
    subgraph Clients["External Clients"]
        Trader[Trading Algorithms]
        MData[Market Data Consumers]
    end

    subgraph Gateway["Network Gateway (Epoll Thread)"]
        Framer[TcpFramer]
        Soup[SoupBinTcpSession]
        OUCH[OuchValidator]
        Risk[RiskGateway]
    end

    subgraph Matching["Matching Core (Pinned Thread)"]
        Matcher[MatchingThread]
        Book[OrderBook]
    end

    subgraph Storage["Persistence (I/O Thread)"]
        WAL[AsyncWalWriter]
        Disk[(NVMe WAL)]
    end
    
    subgraph Egress["Market Data Publisher (Pinned Thread)"]
        ITCH[ItchSnapshot]
        Publisher[Publisher]
    end

    Trader -- TCP --> Framer
    Framer --> Soup
    Soup --> OUCH
    OUCH --> Risk
    Risk -- SpscQueue (Ingress) --> Matcher
    Matcher --> Book
    
    Matcher -- SpscQueue (WAL) --> WAL
    WAL --> Disk
    
    Matcher -- SpscQueue (Egress) --> ITCH
    ITCH --> Publisher
    Publisher -- UDP Multicast --> MData
```

---

## 2. Package / Dependency Graph
Illustrates the strict "dependency direction" (outer layers depending on inner layers, with `utils` at the bottom).

```mermaid
graph TD
    classDef domain fill:#f9f,stroke:#333,stroke-width:2px;
    classDef base fill:#bbf,stroke:#333,stroke-width:2px;
    
    net[hft::net]:::domain
    protocol[hft::protocol]:::domain
    storage[hft::storage]:::domain
    matcher[hft::matcher]:::domain
    risk[hft::risk]:::domain
    utils[hft::utils]:::base
    diagnostics[hft::diagnostics]:::base

    net --> protocol
    net --> utils
    protocol --> utils
    
    risk --> utils
    
    storage --> utils
    
    matcher --> utils
    matcher --> diagnostics
    
    net -. pushes .-> matcher
    matcher -. pushes .-> storage
    matcher -. pushes .-> protocol
```

---

## 3. Thread & Runtime Topology
Mapping logical threads to physical CPU cores.

```mermaid
flowchart LR
    subgraph Socket_0["NUMA Node 0 (Trading Socket)"]
        Core_2["Core 2 (isolcpus)"] --> MT[MatchingThread]
        Core_4["Core 4 (isolcpus)"] --> NT[Network Ingress Epoll]
        Core_6["Core 6 (isolcpus)"] --> PT[Publisher Thread]
        Mem_0[Local Arena Memory / HugePages]
    end

    subgraph Socket_1["NUMA Node 1 (Storage Socket)"]
        Core_1["Core 1"] --> WT[WAL Writer Thread]
        Mem_1[WAL Buffers]
        NVMe[(PCIe NVMe)]
    end
    
    NT -- SpscQueue --> MT
    MT -- SpscQueue --> PT
    MT -- Cross-Socket SpscQueue --> WT
    WT --> NVMe
```

---

## 4. Memory Layout (Zero-Allocation)
Illustrates how `SlabAllocator` pre-allocates contiguous chunks of memory at boot.

```mermaid
block-beta
    columns 1
    Title("Slab Allocator Memory Layout (aligned to 64 bytes)")
    block:Arena
        columns 4
        A1["Order Node 1"] A2["Order Node 2"] A3["Order Node 3"] A4["... Node N"]
    end
    block:FreeList
        columns 3
        F1("HeadPtr") space F2("Next Free Index")
    end
```

---

## 5. Order Lifecycle (State Machine)
The deterministic lifecycle of an order from arrival to execution.

```mermaid
stateDiagram-v2
    [*] --> TcpFramer: Network Bytes Received
    TcpFramer --> OuchValidator: Cast to OuchEnterOrder
    OuchValidator --> RiskGateway: Pass Validation
    RiskGateway --> SpscQueue: Enqueue (Ingress)
    SpscQueue --> MatchingThread: Dequeue
    MatchingThread --> OrderBook: Insert
    
    state OrderBook {
        Inserted --> Crossed: Price crosses opposite side
        Inserted --> Resting: Placed on Price Level
        Crossed --> Executed: Partial/Full Fill
        Resting --> Cancelled: OuchCancelOrder received
    }
    
    Executed --> SpscQueueEgress: Enqueue Execution
    Cancelled --> SpscQueueEgress: Enqueue Cancel
    SpscQueueEgress --> Publisher: Multicast
```

---

## 6. Execution Pipeline (Timing Diagram)
Demonstrates the hot-path latency profile. *(Ambiguity Note: Exact nanosecond values are representative of standard C++20 optimization assumptions on ~3.5GHz CPUs, not verified by live hardware telemetry in this context).*

```mermaid
sequenceDiagram
    participant OS as Kernel (Epoll)
    participant Net as Gateway (TcpFramer)
    participant Core as Matcher (OrderBook)
    participant Out as Egress (Publisher)

    OS->>Net: epoll_wait unblocks (T+0ns)
    Note over Net: SIMD parse, OUCH valid<br/>(T+15ns)
    Net->>Core: placement-new to SpscQueue<br/>(T+25ns)
    Note over Core: Wait-free dequeue<br/>(T+35ns)
    Note over Core: L1 Cache Hit Limit Lookup<br/>(T+45ns)
    Note over Core: Mutate Intrusive List<br/>(T+65ns)
    Core->>Out: placement-new Execution<br/>(T+80ns)
    Note over Out: ITCH 5.0 Serialization<br/>(T+95ns)
    Out->>OS: sendto() UDP<br/>(T+120ns)
```

---

## 7. WAL & Recovery Pipeline
How the engine recovers state from disk.

```mermaid
sequenceDiagram
    participant Replay as WalReplayer
    participant Disk as File System
    participant Core as OrderBook
    participant Net as SoupBinTcpSession

    Replay->>Disk: Read snapshot.bin (mmap)
    Disk-->>Replay: Zero-copy pointer to book
    Replay->>Core: Restore memory state
    Replay->>Disk: Open wal.bin (O_DIRECT)
    loop For each WAL block
        Disk-->>Replay: 64KB buffer
        Replay->>Replay: Validate CRC32
        Replay->>Core: Apply missing mutations
    end
    Note over Core: Engine is perfectly synced
    Core->>Net: Signal Ready
    Net->>Clients: Accept TCP connections
```

---

## 8. Class Diagram: Matching Engine
Data structure relationships for the zero-allocation matching core.

```mermaid
classDiagram
    class OrderBook {
        +insert_order(order: Order*)
        +cancel_order(order_id: uint64_t)
        +execute_cross()
        -SparsePageTable price_levels
    }
    
    class PriceLevel {
        +uint64_t price
        +uint32_t total_volume
        +Order* head
        +Order* tail
    }

    class Order {
        +uint64_t id
        +uint64_t price
        +uint32_t qty
        +Side side
        +Order* next
        +Order* prev
    }

    class SlabAllocator {
        +allocate() void*
        +deallocate(ptr: void*)
    }

    OrderBook "1" *-- "many" PriceLevel : manages
    PriceLevel "1" o-- "many" Order : intrusive list
    Order "1" --> "1" SlabAllocator : memory sourced from
```

---

## 9. Research Workflow (PyBind11)
How quants interact with the engine.

```mermaid
flowchart LR
    subgraph "C++ Runtime"
        Book["OrderBook C++ Arrays"]
    end
    
    subgraph "PyBind11 Bridge"
        View["memoryview zero-copy export"]
    end
    
    subgraph "Python Interpreter"
        NP["NumPy Arrays"]
        Jupyter["Jupyter Notebook"]
        Model["ML Models"]
    end

    Book --> View
    View --> NP
    NP --> Jupyter
    NP --> Model
```

---

## 10. CI / Benchmark Pipeline
*(Ambiguity Note: Since physical CI configuration files like `.github/workflows` were not defined in the source tree, this diagram represents the logical pipeline executed via the `CMakeLists.txt` structures).*

```mermaid
flowchart TD
    Commit["Git Push"] --> Build["CMake (GCC 12+ C++20)"]
    
    Build --> TestUnit["Unit Tests (Zero-Alloc Asserts)"]
    Build --> TestChaos["Chaos / Differential Tests"]
    Build --> BenchMicro["Google Benchmark (Micro)"]
    
    BenchMicro --> Check["Latency Regression Check"]
    
    Check -- Pass --> Soak["Soak Tests (bench_soak.cpp)"]
    Check -- Fail --> Alert["Reject PR"]
    
    Soak --> Report["Publish docs/metrics"]
```

---

## 11. Dashboard / Telemetry Flow
How `perf_counter` and `latency_tracker` data becomes visualizations.

```mermaid
flowchart LR
    Matcher[MatchingThread] -- rdtsc delta --> Hdr[Wait-free HDR Histogram]
    Hdr -- async flush --> CSV[metrics.csv]
    CSV -- python script --> HTML[Static Dashboard HTML]
    HTML -- nginx --> WebBrowser[Quant / DevOps]
```

---

## 12. Experiment Pipeline
*(Ambiguity Note: The implementation does not explicitly define an A/B testing "Experiment Pipeline" in the C++ core. Experiments are logically assumed to be conducted by deploying a `DifferentialTest` or a Shadow Engine instance that reads multicast ingress without publishing egress).*

```mermaid
flowchart TD
    Ingress["Live Ingress Switch"] --> Split["Port Mirroring / Multicast"]
    
    Split --> Prod["Production Engine"]
    Split --> Exp["Shadow Engine (Experiment branch)"]
    
    Prod --> LiveEgress["Live Market Data / Executions"]
    Exp --> Drop["Drop Egress"]
    Exp --> Log["Log Latency/Fills for Analysis"]
```
