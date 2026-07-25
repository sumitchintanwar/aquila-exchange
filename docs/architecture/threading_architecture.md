# Aquila Exchange Engine: Threading Architecture

This document outlines the threading model of the Aquila High-Frequency Trading Engine. The core philosophy is absolute isolation: threads are pinned to physical CPU cores, synchronization primitives (mutexes, locks) are strictly prohibited on the hot path, and communication occurs exclusively through wait-free Single-Producer Single-Consumer (SPSC) ring buffers.

---

## 1. Thread Responsibilities

The engine divides work into distinct, highly specialized thread domains to ensure the matching core is never interrupted by I/O.

### Thread Interaction Diagram
```mermaid
flowchart TD
    subgraph S1["Socket 0 (Trading Node)"]
        Net["Ingress Thread (Epoll)"]
        Match["Matching Core Thread"]
        Pub["Publisher Thread"]
        
        Net -->|"SpscQueue (Ingress)"| Match
        Match -->|"SpscQueue (Egress)"| Pub
    end
    
    subgraph S2["Socket 1 (Storage Node)"]
        WAL["WAL Background Thread"]
        Match -->|"SpscQueue (WAL)"| WAL
    end
```

- **Ingress Thread (Epoll):** Handles network sockets, parses SoupBinTCP framing, and validates OUCH messages. It acts as the Producer for the matching core.
- **Matching Core Thread:** The heart of the engine. It continuously polls the Ingress queue, mutates the Order Book, and acts as the Producer for the Egress and WAL queues.
- **Publisher Thread:** Consumes executions from the Egress queue and serializes them into ITCH 5.0 UDP multicast packets.
- **WAL Background Thread:** Consumes events from the WAL queue and writes them in 64KB batches to NVMe storage.

---

## 2. Affinity & CPU Pinning

To prevent the OS scheduler from preempting our threads or migrating them across cores (which destroys L1/L2 cache locality), the engine enforces strict CPU pinning.

1. **OS Level (`isolcpus`):** The Linux kernel boot parameters are configured with `isolcpus=2,4,6`. The kernel scheduler will never assign standard user-space tasks or hardware interrupts to these cores.
2. **Application Level (`pthread_setaffinity_np`):** At startup, each C++ thread explicitly binds itself to one of the isolated cores using the `sched_setaffinity` API.

---

## 3. Synchronization & Queues

Traditional synchronization (e.g., `std::mutex`, `std::condition_variable`) involves putting threads to sleep via the OS futex system. This introduces microsecond-scale context switching latency. 
The Aquila engine uses **Wait-Free Polling**. 

- Threads run in an infinite `while(true)` loop.
- They poll the `SpscQueue` for new data.
- If the queue is empty, they execute a `_mm_pause()` instruction. This prevents the CPU from aggressively speculating and burning power, while keeping the thread immediately ready to resume execution without OS involvement.

---

## 4. Memory Ordering

The C++11 memory model is leveraged to provide lock-free synchronization across CPU cores without triggering full hardware memory fences (`MFENCE`).

### Sequence Diagram: Cross-Thread Memory Ordering
```mermaid
sequenceDiagram
    participant In as "Ingress Thread"
    participant Q as "SpscQueue"
    participant Out as "Matching Thread"

    Note over In: Parse OUCH Message
    In->>Q: Write Data to Slot
    In->>Q: std::atomic::store (memory_order_release)
    Note over Out: Polling queue...
    Q->>Out: std::atomic::load (memory_order_acquire)
    Note over Out: Data is guaranteed visible
    Note over Out: Execute Trade
```

- **Producer (`memory_order_release`):** Guarantees that the data written to the queue slot is flushed to the L3 cache *before* the tail index is updated.
- **Consumer (`memory_order_acquire`):** Guarantees that reads from the queue slot happen *after* the updated tail index is observed.

---

## 5. False Sharing Prevention

When multiple threads operate on the `SpscQueue`, they must update the `head_idx` (Consumer) and `tail_idx` (Producer). If these two 8-byte integers reside on the same 64-byte cache line, modifying one will invalidate the L1 cache of the other thread's CPU core.

To prevent this "cache line bouncing", the engine implements strict padding:

```cpp
struct alignas(64) SpscQueue {
    alignas(64) std::atomic<size_t> tail_idx;
    uint8_t hardware_interference_padding_1[56];
    
    alignas(64) std::atomic<size_t> head_idx;
    uint8_t hardware_interference_padding_2[56];
};
```
This forces the CPU to map the Producer's index and the Consumer's index to completely isolated L1 cache lines.

---

## 6. Execution Timing Pipeline

The strict thread separation allows the hot-path to operate with zero interruptions.

### Timing Diagram (Hot-Path Latency)
```mermaid
sequenceDiagram
    participant T1 as "Thread: Ingress"
    participant T2 as "Thread: Matcher"
    participant T3 as "Thread: Publisher"

    Note over T1: T+0ns: Network packet rx
    Note over T1: T+15ns: Parse & Validate
    T1->>T2: T+20ns: SpscQueue Enqueue
    Note over T2: T+30ns: Dequeue
    Note over T2: T+60ns: Mutate OrderBook
    T2->>T3: T+70ns: SpscQueue Enqueue
    Note over T3: T+80ns: Dequeue
    Note over T3: T+100ns: UDP sendto()
```

---

## 7. Thread Lifecycle & State Transitions

The overarching engine state dictates the behavior of the individual threads.

### Engine State Machine
```mermaid
flowchart TD
    Init["Initializing (Boot)"]
    Recover["Recovery Mode"]
    Ready["Ready State"]
    Active["Active Trading"]
    Shutdown["Graceful Shutdown"]
    
    Init -->|"Mmap Snapshot & Alloc Arenas"| Recover
    Recover -->|"Replay WAL SpscQueue"| Ready
    Ready -->|"Clock triggers Market Open"| Active
    Active -->|"Clock triggers Market Close"| Shutdown
    Shutdown -->|"Flush WAL, write Snapshot"| Init
```

During **Recovery Mode**, the Ingress and Publisher threads are deliberately paused. The WAL thread reverses its polarity (acting as a Producer instead of a Consumer), rapidly injecting historical events into the Matching Core to rebuild state. Once synchronized, the threads transition to the **Active Trading** state, restoring standard topologies.
