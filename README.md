# Aquila Exchange Engine

**A sub-microsecond, zero-allocation C++20 High-Frequency Trading (HFT) Matching Core.**

Aquila is a deterministic, mechanically sympathetic execution venue engineered from the ground up for absolute tail-latency minimization. It ingests binary [OUCH 4.2](https://www.nasdaqtrader.com/content/technicalsupport/specifications/TradingProducts/Ouch4.2.pdf) orders over [SoupBinTCP](https://www.nasdaqtrader.com/content/technicalsupport/specifications/TradingProducts/SoupBinTcp.pdf), processes execution logic against a Sparse Page Table OrderBook, and disseminates [ITCH 5.0](https://www.nasdaqtrader.com/content/technicalsupport/specifications/dataproducts/NQTVITCHspecification.pdf) market data over UDP Multicast.

---

## ⚡ Performance Profile

Measured wire-to-wire (from `epoll_wait` unblocking on network ingress, through the matching core, to `sendto()` on network egress) on isolated AMD EPYC / Intel Xeon sockets.

| Metric | Latency / Value | Mechanism |
|--------|-----------------|-----------|
| **Median (p50) Latency** | `~285ns` | Entirely L1 Cache Resident |
| **Tail (p99) Latency** | `~380ns` | Isolated L3 Cache Fetch |
| **Throughput** | `> 5M Ops/sec` | SPSC Wait-Free Lockless Ring Buffers |
| **Dynamic Allocations** | `0` | Strictly Boot-Time `SlabAllocator` |

*For exact measurement methodologies and CPU isolation (`isolcpus`, C-States) requirements, see the [Performance Engineering Report](docs/reports_and_reviews/performance_engineering_report.md).*

---

## 🧠 Engineering Philosophy: Absolute Mechanical Sympathy

Aquila rejects standard software engineering abstractions in favor of bare-metal optimization:
- **Zero-Allocation Hot Path:** The words `new`, `malloc`, `delete`, and standard containers (`std::map`, `std::vector`) are violently prohibited. Memory is mounted via `mmap` at boot into a 4GB Arena and managed via intrusive LIFO free-lists.
- **Lock-Free Synchronization:** `std::mutex` and OS futexes are banned. Threads communicate exclusively via strictly memory-ordered (`std::memory_order_acquire/release`) SPSC queues.
- **Cache Line Immunity:** All inter-thread structs are padded with 56 bytes (`alignas(64)`) to enforce physical Cache Line separation, perfectly eradicating False Sharing cache bouncing.
- **TLB Thrashing Eradication:** Virtual Memory is mapped explicitly over 1GB `MAP_HUGETLB` Huge Pages to ensure the TLB never overflows during Sparse Page Table traversals.
- **SIMD Parsing:** Network payloads are sliced and translated via AVX2 intrinsic operations (`_mm256_*`).

---

## 🏛️ System Architecture

```mermaid
flowchart TD
    subgraph Ingress["Socket 0: Network Ingress (TCP)"]
        Epoll["Epoll Event Loop"]
        Framer["SIMD TCP Framer"]
        OUCH["OUCH 4.2 Validator"]
        
        Epoll --> Framer
        Framer --> OUCH
    end
    
    subgraph Core["Socket 0: Matching Core"]
        Matcher["Order Matching Engine"]
        Book["Sparse Array Order Book"]
        
        Matcher <-->|"Intrusive Linked List"| Book
    end
    
    subgraph Egress["Socket 0: Market Data Egress (UDP)"]
        ITCH["ITCH 5.0 Serializer"]
        Pub["UDP Multicast Publisher"]
        
        ITCH --> Pub
    end
    
    subgraph Storage["Socket 1: Storage Node (NVMe)"]
        WAL["Async WAL Writer"]
        Disk[("NVMe Direct I/O (O_DIRECT)")]
        
        WAL --> Disk
    end
    
    OUCH -->|"SpscQueue (Ingress)"| Matcher
    Matcher -->|"SpscQueue (Egress)"| ITCH
    Matcher -->|"SpscQueue (WAL)"| WAL
```

*(Note: All inter-thread SPSC Queues operate across isolated physical CPU cores with `_mm_pause()` wait-free polling loops).*

---

## 📚 Comprehensive Documentation

The engine's mechanics are exhaustively documented. Start with the Developer Guide to onboard, and dive into the subsystems to understand the math.

### Operations & Onboarding
- [📖 Complete Developer Guide](docs/manuals/DEVELOPER_GUIDE.md): Build, Debug, Run, and Contribute.
- [🛠️ Operations Manual](docs/manuals/operations_manual.md): SRE guidelines, bare-metal provisioning, and EOD snapshotting.
- [🧪 Testing Handbook](docs/manuals/testing_handbook.md): Chaos engineering, LLVM libFuzzer, and differential testing.

### Deep Architectural Dives
- [🏗️ Master Architecture Document](docs/architecture/master_architecture_document.md): The overarching structural design.
- [💾 Memory Architecture](docs/architecture/memory_architecture.md): Slab Allocators, Huge Pages, and Cache Alignment.
- [🧵 Threading Architecture](docs/architecture/threading_architecture.md): `isolcpus`, NUMA affinity, and lock-free memory models.
- [🌐 Networking Architecture](docs/architecture/networking_architecture.md): SoupBinTCP session management and Multicast Sequencing.

### Audits & Audits
- [⚖️ Architecture Decision Records (ADRs)](docs/architecture/architecture_decision_records.md): The context behind banning exceptions and standard maps.
- [📊 Performance Engineering Report](docs/reports_and_reviews/performance_engineering_report.md): Tail-latency HDR histograms and benchmark validation.
- [🔍 Repository Remediation Report](docs/reports_and_reviews/remediation_report.md): The ongoing stabilization sprint eradicating legacy standard exceptions.

---

## 🚀 Getting Started

### Requirements
- Linux (Debian/Ubuntu preferred for PMU access).
- GCC 12+ or Clang 15+ (Requires **C++20**).
- Dual-Socket Motherboard (preferred for NUMA binding testing).

### Build
```bash
git clone https://github.com/sumitchintanwar/aquila-exchange.git
cd aquila-exchange
mkdir build && cd build

# Compile with maximum optimization and Link-Time Optimization (LTO)
cmake -DCMAKE_BUILD_TYPE=Release ..
make -j$(nproc)
```

### Run Benchmarks
```bash
# Pin to physical core 0 and bind memory to node 0
numactl --cpunodebind=0 --membind=0 ./benchmarks/micro/bench_orderbook
```
