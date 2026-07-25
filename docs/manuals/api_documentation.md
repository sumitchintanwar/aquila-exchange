# Aquila Exchange Engine: API Documentation

This document outlines the Application Programming Interfaces (APIs) available within the Aquila Exchange ecosystem. 

Unlike standard web applications, this system does not expose REST or GraphQL endpoints. Communication occurs either via raw binary network sockets (Protocols), direct memory maps (Research), or C++ headers (Internal APIs).

---

## 1. Protocol APIs (Client-Facing)

The primary interface for external trading clients is the binary wire protocol.

### SoupBinTCP Session API
Provides logical session management.
* **`Login Request` (Packet Type 'L')**: Client sends Username (6 bytes), Password (10 bytes), and Requested Sequence Number.
* **`Login Accepted` (Packet Type 'A')**: Server replies with Session ID.
* **`Client Heartbeat` (Packet Type 'R')**: Must be sent by client every 1000ms during inactivity.

### OUCH 4.2 Ingress API
The native binary format for submitting orders over SoupBinTCP.
```cpp
// C++ Struct Mapping (alignas(1))
struct OuchEnterOrder {
    char     packet_type;   // Always 'O'
    char     order_token[14];
    char     buy_sell;      // 'B' or 'S'
    uint32_t shares;
    char     stock[8];
    uint32_t price;
    uint32_t time_in_force;
    char     firm[4];
    char     display;
    char     capacity;
    char     intermarket_sweep;
    uint32_t minimum_quantity;
    char     cross_type;
    char     customer_or_firm;
};
```
*Note: All integer fields (shares, price) must be sent in Network Byte Order (Big-Endian).*

### ITCH 5.0 Egress API
The binary multicast stream publishing market data.
* **`Add Order` (Packet Type 'A')**: Broadcast when an order rests on the book.
* **`Order Executed` (Packet Type 'E')**: Broadcast when two orders match.
* **`Order Cancelled` (Packet Type 'X')**: Broadcast when resting liquidity is removed.

---

## 2. Public C++ APIs (Internal Subsystems)

For developers extending the engine, the internal C++ interfaces are fully decoupled via SPSC Queues.

### Matching Engine API
```cpp
namespace hft::domain::matcher {
    class OrderBook {
    public:
        // O(1) Intrusive List Insertion
        void insert_order(Order* order);
        
        // O(1) Unlinking
        void cancel_order(uint64_t order_token);
        
        // Executes the cross spread and generates ExecutionReports
        void execute_cross();
    };
}
```

### Network Gateway API
```cpp
namespace hft::domain::net {
    class TcpFramer {
    public:
        // Invoked directly by Epoll when the socket becomes readable
        void on_readable(int socket_fd);
        
        // Parses SoupBinTCP length headers and dispatches payloads
        void slice_and_dispatch();
    };
}
```

---

## 3. Replay & Recovery APIs

Used by Site Reliability Engineers (SRE) and client support teams to reconstruct states.

### C++ Recovery API
```cpp
namespace hft::domain::storage {
    class WalReplayer {
    public:
        // Load the End-of-Day memory snapshot
        void hydrate_snapshot(const std::string& snapshot_path);
        
        // Replay binary WAL structs up to a specific sequence number
        void replay_events(const std::string& wal_path, uint64_t stop_sequence);
    };
}
```

### Replay Data Flow
```mermaid
sequenceDiagram
    participant SRE as "SRE Terminal"
    participant R as "WalReplayer"
    participant Core as "MatchingCore"
    participant Disk as "NVMe Storage"
    
    SRE->>R: replay_events(stop_sequence=1500000)
    R->>Disk: mmap("wal_live.bin")
    Disk-->>R: Binary memory mapping
    
    loop Until Seq == 1500000
        Note over R: Decode 64KB Chunk
        R->>Core: insert_order() / cancel_order()
    end
    
    Note over Core: Engine state is perfectly restored
    R-->>SRE: "Replay Successful"
```

---

## 4. Research APIs (PyBind11)

Quantitative Researchers must analyze the order book without interrupting the live C++ execution. The engine provides zero-copy Python bindings.

### Python Integration API
```python
import Aquila_hft as hft
import numpy as np

# Connect to the live Memory Arena in Read-Only mode
arena = hft.ArenaMapper("/dev/shm/hft_arena")

# Export the sparse arrays directly to NumPy (Zero-Copy)
bids_view = arena.get_bids_memoryview()
asks_view = arena.get_asks_memoryview()

bids_array = np.asarray(bids_view)

# Calculate VWAP
vwap = np.average(bids_array['price'], weights=bids_array['qty'])
print(f"Current VWAP: {vwap}")
```

### Research Extraction Flow
```mermaid
flowchart LR
    C["C++ SlabAllocator"] -->|"mmap(/dev/shm)"| Shm["Shared Memory (RAM)"]
    Shm -->|"memoryview"| Py["PyBind11 Module"]
    Py -->|"np.asarray"| NP["NumPy Vectorized Ops"]
    
    NP --> Model["ML Predictive Models"]
```

---

## 5. Benchmark APIs

The engine leverages Google Benchmark. The APIs require strict memory barriers to prevent the compiler from optimizing away the hot-path loops.

```cpp
#include <benchmark/benchmark.h>

static void BM_OrderBook_Insert(benchmark::State& state) {
    OrderBook book;
    for (auto _ : state) {
        Order* o = allocate_mock_order();
        
        // The actual API under test
        book.insert_order(o);
        
        // Prevent Dead Code Elimination
        benchmark::DoNotOptimize(book);
        
        // Prevent Loop Unrolling Cache assumptions
        benchmark::ClobberMemory();
    }
}
BENCHMARK(BM_OrderBook_Insert);
```

---

## 6. Configuration APIs

The engine is statically configured via a `production.ini` file. This avoids the overhead of parsing JSON or YAML at runtime.

### `production.ini` Schema
```ini
[Topology]
# Strict CPU affinity pinning
IngressCore=2
MatchingCore=4
PublisherCore=6

[Memory]
# Total size of the HugePage Arena
ArenaSizeGB=4

[Network]
# Multicast Groups
ItchMulticastIP=233.1.2.3
ItchMulticastPort=10000
OuchTcpPort=5000

[Storage]
# Direct I/O paths
WalPath=/mnt/nvme_wal/wal_live.bin
SnapshotPath=/mnt/nvme_snap/snapshot_eod.bin
```
