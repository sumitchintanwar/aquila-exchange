# Design Document: Core Matching Engine Architecture (Phase 1)

**Status:** DRAFT  
**Author:** Principal Software Engineer, Core Systems  
**Audience:** Senior Backend & Systems Engineers  

## 1. Architectural Philosophy & Core Tenets

Building a production-grade High-Frequency Trading (HFT) matching engine requires discarding conventional enterprise software practices. We operate in a domain where tail latency (p99.9) is measured in single-digit microseconds (or nanoseconds with FPGA/kernel bypass), and throughput scales to millions of messages per second per core.

### 1.1 Core Tenets
1.  **Zero-Allocation Steady State:** Dynamic memory allocation (`new`, `malloc`, `std::shared_ptr`) during the critical path is strictly forbidden. It introduces non-deterministic latency (locks within the allocator, OS page faults) and ruins cache locality. All data structures (orders, price levels, network buffers) are pre-allocated at startup via arena or slab allocators.
2.  **Single-Threaded Determinism:** The core matching logic for a given instrument (or shard of instruments) runs on a single, pinned thread. This eliminates the need for locks (mutexes), memory barriers, or atomic operations within the order book itself, resulting in massive performance gains.
3.  **Mechanical Sympathy:** Data structures are designed explicitly for the memory hierarchy (L1/L2/L3 cache). We optimize for spatial locality and predictable branch execution. A cache miss (~100ns) is often more expensive than the entire matching logic for an order.
4.  **O(1) Everything:** Insertions, cancellations, modifications, and matching must execute in bounded, O(1) time. Tree-based structures (O(log N)) are unacceptable due to pointer chasing and cache misses.

---

## 2. System Topology & Data Flow

The exchange operates as a pipeline of highly specialized, decoupled threads communicating via lock-free Single-Producer Single-Consumer (SPSC) ring buffers.

### 2.1 Component Architecture

```text
[External Clients]
      | (TCP/UDP)
+-----v-----+      +-----------+      +------------+      +-------------+
| Gateway   | ---> | Sequencer | ---> | Risk Engine| ---> | Match Engine|
| (Parsing, | (SPSC| (Ordering,| (SPSC| (Pre-trade | (SPSC| (Order Book |
| Framing)  |  Q)  | Journal)  |  Q)  | Checks)    |  Q)  | Logic)      |
+-----------+      +-----------+      +------------+      +-------------+
                                                                | (SPSC Q)
                                                          +-----v-----+
                                                          | Market    |
                                                          | Data Feed |
                                                          | (Multicast|
                                                          +-----------+
```

### 2.2 Threading & NUMA Model
*   **Thread Pinning:** Each pipeline stage is pinned to an isolated CPU core using `sched_setaffinity` or `isolcpus`. OS interrupts are routed away from these cores.
*   **NUMA Awareness:** The Gateway, Risk, and Match Engine for a specific shard must reside on the same NUMA node. SPSC queues are allocated from memory local to that NUMA node to prevent QPI/UPI cross-socket traffic.
*   **Sharding:** The Match Engine is sharded by Symbol (e.g., AAPL on Core 4, TSLA on Core 5). The Sequencer ensures deterministic ordering before demultiplexing to the correct Match Engine shard.

---

## 3. Order Book Data Structures & Memory Layout

This is the most critical section. The choice of data structures dictates cache behavior.

### 3.1 Why Not `std::map` or `std::unordered_map`?
*   `std::map` is typically a Red-Black tree. Operations are O(log N). Every node traversal is a guaranteed cache miss because nodes are scattered across the heap.
*   `std::unordered_map` has O(1) average time, but O(N) worst-case. It suffers from hash collisions, linked-list bucket chaining (cache misses), and periodic rehashing (latency spikes).

### 3.2 The Price Level Index (The "Book")
We represent the bid and ask sides of the book using direct-indexed flat arrays.

**Design Decision: Direct Array Indexing**
Instead of hashing prices, we map prices to array indices. Assuming a tick size of $0.01, a price of $150.25 maps to index `15025`.

```cpp
// Compile-time constraints
constexpr size_t MAX_PRICE_TICKS = 1'000'000; // e.g., $0.00 to $10,000.00

struct PriceLevel {
    Order* head{nullptr};
    Order* tail{nullptr};
    uint64_t total_volume{0};
    uint32_t order_count{0};
    // Pad to 64 bytes to prevent false sharing and align with cache line
    char padding[40]; 
} __attribute__((aligned(64)));

class OrderBookSide {
    // Array of all possible price levels. Pre-allocated.
    // Size: 1,000,000 * 64 bytes = 64 MB. Easily fits in RAM, 
    // hot levels stay in L3 cache.
    PriceLevel levels[MAX_PRICE_TICKS];
    
    // Track the best price (highest bid or lowest ask) to avoid scanning
    uint32_t best_price_index; 
};
```

**Tradeoffs:**
*   *Pros:* O(1) lookup. Zero pointer chasing to find a price level. Highly predictable hardware prefetching.
*   *Cons:* High memory footprint for sparse books or instruments with massive price ranges (e.g., Bitcoin).
*   *Alternatives Considered for Sparse Books:* A multi-level chunked array (similar to a page table) or a highly optimized flat hash map (e.g., Robin Hood hashing) if memory footprint exceeds L3 cache capacity.

### 3.3 Intrusive Order Queues
Orders at a specific price level must be executed in FIFO order. We use **Intrusive Doubly-Linked Lists**.

**Design Decision: Intrusive Lists**
In a standard `std::list`, the list node allocates memory for the user data. In an intrusive list, the user data (the `Order` struct) contains the `next` and `prev` pointers.

```cpp
struct Order {
    uint64_t order_id;
    uint64_t client_id;
    uint32_t price_index;
    uint32_t quantity;
    uint8_t  side; // 0 = Buy, 1 = Sell
    
    // Intrusive pointers
    Order* next{nullptr};
    Order* prev{nullptr};
} __attribute__((aligned(32))); // Align to 32 bytes (half cache line)
```

**Why?**
1.  **Zero Allocation:** When an order arrives, we grab a pre-allocated `Order` struct from our memory pool. We insert it into the `PriceLevel` by simply updating the `next`/`prev` pointers of the `Order` itself. No node allocation required.
2.  **Cache Locality:** When iterating through orders at a price level to match them, the CPU prefetches the `Order` structs.

### 3.4 Order Lookup (O(1) Cancellation)
When a client sends a Cancel Request, they provide an `order_id`. We must find the `Order` in O(1) time.

**Design Decision: Slab Allocator / Direct ID Mapping**
We pre-allocate a massive array of `Order` structs. The `order_id` assigned by the exchange is explicitly designed to encode the array index.

```cpp
constexpr size_t MAX_ORDERS = 10'000'000;
Order order_pool[MAX_ORDERS];

// Finding an order for cancellation is a simple array lookup:
Order* get_order_by_id(uint64_t order_id) {
    // Mask or shift to extract index (assuming generation counter is in upper bits)
    uint32_t index = order_id & INDEX_MASK; 
    return &order_pool[index];
}
```
*Performance Implication:* Canceling an order requires exactly one cache miss (to fetch the `Order` from `order_pool`), followed by O(1) pointer updates to remove it from the intrusive list.

---

## 4. O(1) Matching Engine Mechanics & Invariants

The Matching Engine is a deterministic state machine.

### 4.1 Formal Invariants
The engine continuously asserts these invariants (in debug builds):
1.  `best_bid_price < best_ask_price` (The book is never crossed).
2.  For any `PriceLevel`, `total_volume` equals the sum of `quantity` of all `Order`s in its intrusive list.
3.  If a `PriceLevel` has `head != nullptr`, then `best_price_index` correctly points to the optimal bound.

### 4.2 Pseudo-Code: Processing an Incoming Limit Order (Buy)

```cpp
void process_buy_limit(uint64_t order_id, uint32_t price, uint32_t qty) {
    uint32_t remaining_qty = qty;

    // 1. Matching Phase
    while (remaining_qty > 0 && asks.best_price <= price) {
        PriceLevel& best_ask_level = asks.levels[asks.best_price];
        Order* resting_order = best_ask_level.head;

        if (!resting_order) {
            asks.advance_best_price(); // Find next ask
            continue;
        }

        uint32_t match_qty = min(remaining_qty, resting_order->quantity);
        
        // Generate Trade Event -> SPSC Queue to Market Data/Gateway
        publish_trade(resting_order->order_id, order_id, asks.best_price, match_qty);

        remaining_qty -= match_qty;
        resting_order->quantity -= match_qty;
        best_ask_level.total_volume -= match_qty;

        if (resting_order->quantity == 0) {
            // Remove from intrusive list
            remove_from_list(best_ask_level, resting_order);
            return_to_pool(resting_order);
        }
    }

    // 2. Resting Phase (If not fully filled)
    if (remaining_qty > 0) {
        Order* new_order = allocate_from_pool();
        new_order->order_id = order_id;
        new_order->price = price;
        new_order->quantity = remaining_qty;
        
        bids.insert(price, new_order);
        if (price > bids.best_price) {
            bids.best_price = price;
        }
        
        // Generate Add Event
        publish_add(order_id, price, remaining_qty, SIDE_BUY);
    }
}
```

### 4.3 Complexity Analysis
*   **Insert (Resting):** O(1). Array lookup for price level + update tail pointer of intrusive list.
*   **Cancel:** O(1). Array lookup by `order_id` + intrusive list node removal.
*   **Match:** O(F), where F is the number of resting orders filled. Since F is bounded by the order quantity and typical book depth, this is effectively amortized O(1) for small sweeps. Sweeping deep into the book is inherently more expensive, but scales linearly with the number of counterparties.

---

## 5. IPC and Concurrency (Lock-Free Queues)

Threads communicate exclusively via Single-Producer Single-Consumer (SPSC) lock-free ring buffers.

### 5.1 SPSC Ring Buffer Design
```cpp
template <typename T, size_t Size>
class SPSCRingBuffer {
    alignas(64) std::atomic<size_t> head_{0}; // Written by Producer
    alignas(64) std::atomic<size_t> tail_{0}; // Written by Consumer
    alignas(64) T data_[Size];
    
    // ... push() and pop() using std::memory_order_release/acquire ...
};
```
**Cache Behavior Details:**
*   `head_` and `tail_` are separated by `alignas(64)` to place them on separate cache lines. This prevents **false sharing**, where the producer modifying `head_` would otherwise invalidate the consumer's cache line containing `tail_`.
*   Memory ordering is restricted to `memory_order_release` (producer) and `memory_order_acquire` (consumer) on the atomics. No heavy sequential consistency (`memory_order_seq_cst`) fences are used. On x86_64, release/acquire semantics compile down to standard MOV instructions (no `MFENCE` required), leveraging x86's strong memory model.

---

## 6. Failure Scenarios & Edge Cases

### 6.1 Order Pool Exhaustion
If the pre-allocated `order_pool` fills up (e.g., a runaway algo sending millions of tiny orders without canceling), dynamic allocation is NOT an option.
*   **Handling:** The system must gracefully degrade. The Matching Engine signals backpressure via the SPSC queue. The Gateway intercepts this and begins rejecting new Limit/Add orders with a `ResourceExhausted` reject code, while continuing to process Cancels.

### 6.2 Sequence Number Gaps
The Sequencer tags every message with a monotonically increasing ID. If the Match Engine receives `Seq=105` after `Seq=103`:
*   **Handling:** This is a fatal IPC synchronization error (SPSC queues should guarantee FIFO). The Match Engine must abort immediately (`std::terminate()`) to prevent data corruption. A core dump is generated, and the secondary/backup engine (Phase 5) takes over.

### 6.3 Self-Trade Prevention (STP)
If a firm matches against its own resting order, wash trading rules may be violated.
*   **Handling:** STP is evaluated inside the `while` loop of the matching phase. If `incoming.firm_id == resting.firm_id`, the engine executes an STP rule (Cancel Newest, Cancel Oldest, or Cancel Both). This adds a branch to the critical path, so it must be evaluated using predictable branching (e.g., `if (unlikely(stp_condition))`).

---

## 7. Future Extensibility & Scalability

*   **Multi-Asset Support:** The flat array indexing works well for equities (fixed tick size). For Fixed Income or FX where tick sizes change based on price bands, the indexing function `price_to_index(price)` will be replaced with a branchless tiered lookup function, or a highly optimized Radix tree.
*   **Implied Matching (Options/Futures):** Adding implied orders (e.g., matching a spread via legs) breaks the O(1) complexity. The architecture allows extending the state machine to do recursive sweeps, but requires strict limits on implied depth to maintain bounded latency.
