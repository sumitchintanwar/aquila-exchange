# Hardware Counter Analysis — HFT Exchange Engine

> **Methodology**: Static source analysis. Hardware PMU counters cannot be collected in WSL2/Hyper-V
> due to hypervisor restrictions (`perf_event_paranoid=2`). All findings derive from data structure
> layout, access patterns, and x86-64 microarchitecture first principles. Every anomaly is anchored
> to an exact source file and line number.

---

## 1. L1 Data Cache Misses

### 1a. 🔴 OrderBookSide — PriceLevel Array Working Set Overflow

**Source:** `order_book.hpp:241` — `PriceLevel levels_[MaxTicks]`

**Layout:**
```
PriceLevel  = 64 bytes (alignas(64))
MaxTicks    = 100,000 (bench_order_book)
Array total = 100,000 × 64 = 6.4 MB
L1d cache   = 48 KB (Intel Alder Lake / Sapphire Rapids)
L2 cache    = 1.25 MB
```

**Root Cause:**
The benchmark scatters inserts across 50,000 distinct price indices:
```cpp
preallocated[i]->price_index = (i % 50000) + 100; // bench_order_book.cpp:21
```
This touches 50,000 × 64 = 3.2 MB of the array in effectively random order, blowing
through both L1d and L2. Every `levels_[px]` access in `insert()` is an L2 miss that
hits L3. The hardware stream prefetcher cannot help — the access stride is non-sequential.

**Expected counters:**
```
L1-dcache-load-misses / L1-dcache-loads  ~40–50%
LLC-loads                                 low (data fits in L3)
LLC-load-misses                           near zero
```

**Optimization options:**
1. **Tick compression** — Index levels by `price - mid_price` into a 256-entry sliding
   window array. Active footprint drops from 3.2 MB → 16 KB (256 × 64 B), fully L1d-resident.
2. **2 MB huge pages** — Eliminates DTLB pressure compounding the L2 misses (see §4).
3. **Reduce MaxTicks in bench only** — Use 1,000–4,000 ticks to match realistic exchange
   tick ranges; keeps the benchmark working set inside L2.

**Expected gain:** Sliding-window compression: insert latency 10 ns → 2–3 ns.

---

### 1b. 🟡 SlabAllocator — Free-List Pointer Chasing After Random Deallocs

**Source:** `allocator.hpp:96` — `free_list_ = free_list_->next`

**Root Cause:**
The free-list is initialized in reverse order so sequential allocations traverse
`pool_[0]`, `pool_[1]`… — a perfect hardware-prefetcher stride pattern.

After **arbitrary deallocations**, the list is reordered in non-monotonic address order.
Each `allocate()` call follows a pointer into an arbitrary slab slot; the hardware
stream prefetcher cannot predict it. The `free_list_->next` dereference is a
pointer-chase L1 miss if the target slot is not recently hot.

**Expected counters:**
```
L1-dcache-load-misses  elevated on random free/alloc patterns (~20%)
```

**Optimization options:**
1. **Software prefetch in `allocate()`** — After loading `free_list_`, immediately issue
   `__builtin_prefetch(free_list_->next, 0, 3)`. Hides the next pointer-chase behind
   useful work from the same cycle.
2. **Periodic compaction** — Every 1,000 deallocs, sort free-list by ascending address.
   Restores the sequential stride and re-engages the hardware prefetcher.

**Expected gain:** 2–4 ns per allocation under random free patterns.

---

## 2. LLC Misses

### 2a. 🔴 RiskProfile — `authorized_symbols` Bloats Every Client's Footprint

**Source:** `risk_profile.hpp:22` — `bool authorized_symbols[MAX_SYMBOLS]`

**Layout:**
```
MAX_SYMBOLS              = 10,000
authorized_symbols       = 10,000 × 1 byte = 10 KB per client
RiskProfile total        = ~10.1 KB
std::array<RiskProfile, 256> in RiskGateway = 2.56 MB
```

**Root Cause:**
`RiskProfile` is declared `alignas(64)` but is 10 KB — 157 cache lines. Accessing
`authorized_symbols[symbol_id]` for a diverse market (IDs uniformly over 0–9,999)
generates L2 misses on cold paths. With 256 clients embedded at `profiles_[0..255]`,
the total object is 2.56 MB — all cold except the currently active client.

**Expected counters:**
```
LLC-load-misses   high on first order per client per session
cache-references  elevated when cycling through clients
```

**Optimization options:**
1. **Hot/cold split** — The risk hot path only needs: `max_shares_per_order`,
   `max_notional_per_order`, `current_position`, and rate-limiter state — fits in 64 bytes
   (1 cache line). Move `authorized_symbols` to a separate cold struct loaded only at
   login time.
2. **Bitset compression** — `std::bitset<10000>` uses 1,250 bytes (20 cache lines vs 157),
   an 8× footprint reduction with identical O(1) lookup.

**Expected gain:** Hot `RiskProfile` at 64 bytes eliminates all LLC misses on the risk
path; expected latency drops from ~50 ns (cold) → ~5 ns (warm).

---

## 3. Branch Mispredictions

### 3a. 🟡 DuplicateDetector — O(N) Linear Scan on Every Order

**Source:** `risk_bloom.hpp:23`
```cpp
for (size_t i = 0; i < RING_SIZE; ++i) {   // RING_SIZE = 1024
    if (ring_[i] == hash) return true;
}
```

**Root Cause:**
A linear scan of 1,024 × 8 bytes = 8 KB on every order submission. In legitimate flow
(no duplicates), the inner branch never fires — it is maximally biased (always not-taken)
and the branch predictor saturates it immediately. However:

1. The 8 KB ring blows the L1d on the first scan per burst, forcing L2 fetches for all
   1,024 loads before settling into an L1-resident hot loop.
2. The loop-termination branch (`i < 1024`) creates 1,024 identical BTB entries that can
   alias-collide on processors with 512-entry BTBs (older Zen 2, some Ice Lake configs).

**Expected counters:**
```
branch-misses      low absolute count
instructions/cycle drops to ~0.8 IPC during 8 KB cold scan
```

**Optimization options:**
1. **Open-addressing hash table** — O(1) lookup with two probes. Zero loop branches,
   ~4 ns instead of ~200 ns for a cold 8 KB scan.
2. **Counting Bloom filter** — 256-byte filter with 3 hash functions; ~1% false-positive
   rate, fits in 4 cache lines, completely eliminates the loop.

**Expected gain:** O(1) hash lookup: 200 ns → 5 ns per duplicate check.

---

### 3b. 🟢 OrderBook insert() — Best-Price Branch

**Source:** `order_book.hpp:114`
```cpp
if constexpr (S == Side::BUY) {
    if (px > best_price_index_) best_price_index_ = px;
}
```

The `if constexpr` eliminates one branch entirely at compile time. The remaining runtime
branch is strongly biased in sequential insert patterns. The branch predictor saturates
after a few iterations. **No issue.**

---

### 3c. 🟡 cancel() — `advance_best_price()` Data-Dependent Scan

**Source:** `order_book.hpp:222`
```cpp
while (best_price_index_ > 0 && levels_[best_price_index_].head == nullptr) {
    best_price_index_--;
}
```

**Root Cause:** Scan length K is data-dependent (width of spread at the time of cancel).
The branch predictor cannot learn a stable pattern. Each loop iteration loads
`levels_[...].head` — a pointer that may be an L2 miss if that price level is cold.
These two stalls combine: the branch outcome depends on data that hasn't arrived yet
(load-use dependency), serializing each iteration.

**Optimization options:**
1. **Tracked active-levels set** — A `std::priority_queue<uint32_t>` of non-empty price
   indices; `pop()` on best-level depletion is O(log N) but avoids the linear scan.
2. **AVX2 SIMD scan** — `_mm256_cmpeq_epi64` compares 4 PriceLevel heads per cycle,
   reducing the scan from K iterations → K/4 SIMD iterations.

**Expected gain:** For K < 10, negligible. For K > 100 (wide-spread cancel storms):
50–500 ns saved per cancel.

---

## 4. DTLB Misses

### 4a. 🔴 OrderBookSide — 4 KB Page Table Pressure

**Source:** `order_book.hpp:241`

**Layout:**
```
6.4 MB / 4 KB = 1,600 virtual pages
L1 DTLB capacity: 64 entries (Intel)
L2 DTLB capacity: 1,536 entries
```

**Root Cause:** Random inserts across 50,000 price indices touch 1,600 distinct 4 KB
pages — exceeding the L2 DTLB's capacity. Each DTLB miss triggers a 4-level hardware
page-table walk (~7 sequential memory dereferences, ~50–100 ns on the first cold miss).

**Expected counters:**
```
dTLB-load-misses   3,000–5,000 per 10M inserts after warmup
dTLB-loads         very high
```

**Optimization options:**
1. **2 MB Huge Pages** — `mmap(MAP_HUGETLB)` reduces the page count from 1,600 → 4.
   `bench_tlb.cpp` is specifically designed to measure this benefit.
2. **Sliding-window tick compression** (§1a) — Eliminates the problem at the source by
   reducing the array from 6.4 MB to 16 KB.

**Expected gain:** 2 MB huge pages: 15–40% latency reduction on DTLB-thrashing workloads;
~1–2 ns per insert on this benchmark.

---

## 5. Store Buffer Pressure

### 5a. 🔴 WalWriter — Three fstream::write() Syscalls Per Entry

**Source:** `wal_writer.hpp:73, 76, 87`
```cpp
file_.write(&header,  sizeof(header));         // L73 — syscall #1
file_.write(payload,  payload_length);         // L76 — syscall #2
file_.write(&footer,  sizeof(footer));         // L87 — syscall #3
```

**Root Cause:** `pubsetbuf(nullptr, 0)` at line 29 disables the internal C++ stream
buffer. Each `write()` call falls through to `WriteFile()` (Windows) / `write()` (Linux)
directly. That is **three kernel crossings per WAL entry**.

Each kernel crossing:
- Flushes the CPU store buffer (all pending stores must drain to memory before entering
  kernel context — speculative stores cannot cross the privilege boundary)
- Takes ~1–2 µs for the system call overhead on modern kernels
- Issues a separate DMA transfer to the kernel's page cache

With `SYNC` policy: 3 syscalls × ~2 µs = **~6 µs per entry** dominated by kernel overhead,
not data movement (the actual data is tiny: 20–100 bytes per entry).

**Optimization options:**
1. **`writev()` / `WriteFileGather()`** — Single syscall with a 3-element iovec array.
   Reduces kernel crossings from 3 → 1.
2. **Re-enable C++ stream buffer** — Remove `pubsetbuf(nullptr, 0)`. Use a 4 KB aligned
   buffer; the `streambuf` coalesces the three writes into one `write()` syscall. Add
   explicit `flush()` only at batch boundaries.
3. **`BATCH_100` policy** — Already present; amortizes the 3× overhead across 100 messages.

**Expected gain:** Single-syscall path: 6 µs → 2 µs per entry. For `BATCH_100`:
throughput 166 K/s → 500 K/s appends per second.

---

## 6. ITLB Misses

### 6a. 🟡 TCPSender — `std::function` Indirect Call on Fast Path

**Source:** `tcp_sender.hpp:65`
```cpp
ssize_t sent = send_func_(data, len);   // type-erased virtual dispatch
```

**Root Cause:** `std::function` stores its target in a heap-allocated type-erased
wrapper and calls it through an internal vtable pointer. On every `send_msg()` invocation:

1. The vtable pointer load may miss L1 if `TCPSender` hasn't been called recently
2. The indirect call target address is unknown until the load resolves — the BTB must
   record the call target from a prior execution to predict it
3. The lambda's code page may be in a different instruction cache set than the caller —
   an ITLB miss on cold invocations causes a page-table walk on the instruction stream

The RSB (Return Stack Buffer, ~16 entries) is consumed by this call chain. Under deeply
nested callbacks (TCPSender → lambda → OS send → completion callback), RSB underflow
causes return mispredictions on function return.

**Expected counters:**
```
iTLB-load-misses   low but non-zero on cold paths
branch-misses      moderate on first call after idle period
```

**Optimization options:**
1. **Template the callback** — `template<typename SendFn> class TCPSender`. Compiler
   monomorphizes the call; becomes a direct call, fully BTB-predictable, zero ITLB impact.
2. **Raw function pointer** — `ssize_t (*send_func_)(const uint8_t*, size_t)`. Direct
   call, no heap allocation, predictable BTB. Loses lambda captures — use a context
   pointer parameter instead.
3. **Accept the cost on the slow path** — `send_func_` only executes when the kernel
   socket buffer accepts data. The per-message frequency is typically low. Template the
   hot `send_msg()` path only.

**Expected gain:** Template eliminates 3–5 ns per `send_msg()` call.

---

## 7. Cache Line Bouncing

### 7a. 🟢 SPSCQueue — Correctly Mitigated

**Source:** `spsc_queue.hpp`
```cpp
alignas(64) std::atomic<size_t> head_;
char pad1_[128];   // Exceeds cache line AND adjacent-sector prefetcher boundary
alignas(64) std::atomic<size_t> tail_;
char pad2_[128];
```

The 128-byte padding separates `head_` and `tail_` by two full cache lines, defeating
both L1 false-sharing and the Intel adjacent-sector prefetcher (which pre-fetches
paired 64-byte sectors into a 128-byte logical block). The producer holds `head_` in
M-state; the consumer holds `tail_` in M-state. They never share a line. **No action needed.**

---

### 7b. 🔴 RiskGateway — Three Separate Memory Regions Per Client Validation

**Source:** `risk_gateway.hpp:77–80`
```cpp
std::array<RiskProfile, 256>       profiles_;            // 2.56 MB, base A
std::array<RateLimiter, 256>       rate_limiters_;       // base B (different region)
std::array<DuplicateDetector, 256> duplicate_detectors_; // 256 × 8 KB = 2 MB, base C
std::array<uint32_t, MAX_SYMBOLS>  last_traded_price_;   // 40 KB, base D
```

**Root Cause:** `validate_order(client_id=c)` performs four distinct memory region
accesses — `profiles_[c]`, `rate_limiters_[c]`, `duplicate_detectors_[c]`,
`last_traded_price_[symbol_id]` — each at a completely different base address separated
by megabytes. The total per-client cold footprint is:
```
10 KB (profile) + sizeof(RateLimiter) + 8 KB (ring) + 4 B (LTP) ≈ 18+ KB
```
For two simultaneous clients, the combined working set (~36 KB) saturates L1d (48 KB).
Any third concurrent client causes cache evictions of the first client's data, generating
L2 or LLC misses on the next access to that client.

The MESI protocol: if two CPU cores each try to validate different clients and both
access `last_traded_price_[]` (shared read), each write to `last_traded_price_[symbol_id]`
via `update_ltp()` from a market data thread downgrades all other cores' copies of that
cache line from `S` (Shared) to `I` (Invalid), causing a cache-line bounce.

**Optimization options:**
1. **Per-client hot context struct (64 bytes):**
   ```cpp
   struct alignas(64) ClientHotContext {
       uint32_t max_shares;
       uint32_t max_notional_hi;
       int64_t  current_position;
       uint64_t rate_tokens;
       uint64_t rate_window_start;
       // ... fits in 64 bytes
   };
   std::array<ClientHotContext, 256> hot_contexts_; // 16 KB total — fully L1d-resident
   ```
2. **Move DuplicateDetector to cold path** — Access only on suspected duplicates; use a
   Bloom filter as a fast pre-filter before touching the 8 KB ring.
3. **Read-only LTP via seqlock** — Replace the plain array write/read for `last_traded_price_`
   with a seqlock (`atomic<uint32_t>` version counter + value). Eliminates the
   write-induced line invalidation when market data threads update LTP.

**Expected gain:** Per-client 64-byte hot context: validate_order cold latency 50 ns → 5 ns.

---

## Summary Table

| # | Counter Type | Subsystem | Severity | Root Cause | Expected Gain |
|---|--------------|-----------|----------|------------|---------------|
| 1a | L1d miss | `OrderBookSide::levels_[]` | 🔴 High | 6.4 MB random-access working set | 10 ns → 2–3 ns |
| 1b | L1d miss | `SlabAllocator` free-list | 🟡 Med | Pointer chasing after random deallocs | 2–4 ns saved |
| 2a | LLC miss | `RiskProfile::authorized_symbols` | 🔴 High | 10 KB struct, 2.56 MB total | 50 ns → 5 ns |
| 3a | Branch miss | `DuplicateDetector` ring scan | 🟡 Med | O(1024) linear scan per order | 200 ns → 5 ns |
| 3b | Branch miss | `insert()` best-price branch | 🟢 None | `if constexpr` + biased branch | No change needed |
| 3c | Branch miss | `advance_best_price()` | 🟡 Med | Data-dependent scan length | 50–500 ns for wide spreads |
| 4a | DTLB miss | `OrderBookSide` 4 KB pages | 🔴 High | 1,600 pages, 1,536-entry DTLB | 1–2 ns per insert |
| 5a | Store stall | `WalWriter` 3× `write()` | 🔴 High | 3 syscalls per WAL entry | 6 µs → 2 µs |
| 6a | ITLB miss | `TCPSender::send_func_` | 🟡 Med | `std::function` virtual dispatch | 3–5 ns per send |
| 7a | Cache bounce | `SPSCQueue` head/tail | 🟢 None | Correctly padded 128 bytes | No change needed |
| 7b | Cache bounce | `RiskGateway` 3-array access | 🔴 High | 3 separate regions per client | 50 ns → 5 ns |

---

## Bare-Metal Linux Measurement Commands

```bash
# Order book — L1/LLC/DTLB/branch profile
perf stat -e cycles,instructions,\
L1-dcache-loads,L1-dcache-load-misses,\
LLC-loads,LLC-load-misses,\
branch-instructions,branch-misses,\
dTLB-loads,dTLB-load-misses,\
iTLB-loads,iTLB-load-misses \
./bench_order_book.elf 2>&1

# Derive IPC, miss rates from output:
# IPC            = instructions / cycles
# L1 miss rate   = L1-dcache-load-misses / L1-dcache-loads
# Branch MPR     = branch-misses / branch-instructions
# DTLB miss rate = dTLB-load-misses / dTLB-loads

# Flamegraph — find hottest instructions
perf record -g --call-graph=dwarf ./bench_order_book.elf
perf script | stackcollapse-perf.pl | flamegraph.pl > flame.svg

# Store-buffer / memory bandwidth analysis (Intel VTune)
vtune -collect memory-access -result-dir vtune_out ./bench_order_book.elf
vtune -report summary -result-dir vtune_out
```
