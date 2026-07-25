# Design Document: Reliability, Persistence & Recovery (Phase 5)

**Status:** DRAFT
**Author:** Principal Software Engineer, Reliability Engineering
**Audience:** Core Developers, Operations

## 1. Executive Summary

A matching engine that is fast but loses trades during a crash is worthless. We must persist state with absolute reliability, but we cannot allow disk I/O to block the critical path. The latency budget for persisting an order is < 1µs.

This document details the Write-Ahead Log (WAL) and Snapshot architectures required to achieve microsecond-latency persistence and fast (sub-second) crash recovery.

---

## 2. The Persistence Architecture

Persistence is decoupled from the Matching Engine thread to ensure determinism and bounded latency.

### 2.1 The Sequencer / Journal Thread
All incoming OUCH messages pass through a dedicated `Sequencer` thread *before* reaching the Match Engine.

**Responsibilities:**
1.  Assign a monotonically increasing global sequence number.
2.  Write the payload to the Write-Ahead Log (WAL) on disk.
3.  Forward the sequenced payload to the Match Engine via SPSC queue.

*Critical Invariant:* The Match Engine must never process a message that has not been safely persisted to the WAL. If the machine loses power, the WAL must contain every message the Match Engine acted upon.

### 2.2 Memory-Mapped I/O (mmap)
Standard `write()` syscalls require context switches and copying data from user space to kernel buffers.

**Design Decision:** We use `mmap` with `MAP_SHARED` to map a large file (e.g., 10GB pre-allocated on a fast NVMe SSD) directly into the Sequencer's address space.

```cpp
// Pseudo-code for mmap WAL
int fd = open("/mnt/nvme/journal.wal", O_RDWR | O_CREAT | O_DIRECT, 0666);
ftruncate(fd, WAL_SIZE); // Pre-allocate the entire file
void* wal_memory = mmap(NULL, WAL_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);

// Writing to the WAL is just a memory copy (CPU cache -> DRAM)
// The OS page cache asynchronously flushes it to the NVMe drive.
memcpy((char*)wal_memory + current_offset, message_payload, msg_length);
current_offset += msg_length;
```

### 2.3 Bypassing the Page Cache (O_DIRECT)
For absolute guarantee of durability, relying on the OS page cache flush is risky during a kernel panic. Advanced deployments use `O_DIRECT` to bypass the page cache entirely and write directly to the NVMe controller (often using `io_uring` or SPDK for asynchronous, zero-copy NVMe access).

---

## 3. High Availability (HA) & Redundancy

A single NVMe drive failure cannot halt trading.

### 3.1 Primary-Backup Replication (Active-Passive)
We run a Primary Matching Engine and a Secondary (Backup) Engine simultaneously.

*   The Primary receives TCP traffic from the Gateway, sequences it, writes to its local WAL, and matches it.
*   The Primary multicasts the *Sequenced* inbound messages to the Secondary via a dedicated low-latency network link.
*   The Secondary receives the sequenced messages, writes them to its local WAL, and feeds them into its own Match Engine.
*   Because the Match Engine is deterministic (Phase 2), the Secondary's state will perfectly mirror the Primary's state.

### 3.2 Failover Mechanics
If the Primary dies (detected via missing UDP heartbeats):
1.  The Gateway immediately reroutes OUCH traffic to the Secondary.
2.  The Secondary promotes itself to Primary.
3.  The Secondary begins transmitting execution reports (which were previously suppressed).

---

## 4. Snapshots & Fast Recovery

If the entire cluster goes down (e.g., power failure), we must recover the state from disk. Replaying a full day's WAL (potentially billions of messages) takes too long.

### 4.1 Periodic State Snapshots
A dedicated background thread periodically (e.g., every 5 minutes) captures the entire state of the Order Book.

**Challenge:** How do we snapshot the book without locking it (which would violate our O(1) lock-free guarantee)?

**Solution (Copy-on-Write / Delta Snapshots):**
1.  The Snapshot thread signals the Match Engine to "cut a snapshot at Sequence N".
2.  The Match Engine briefly pauses (nanoseconds), marks its current memory arenas as "Read Only", and allocates a new working arena.
3.  The Match Engine resumes matching into the new arena.
4.  The Snapshot thread safely dumps the "Read Only" arena to disk in the background.

### 4.2 The Recovery Sequence
1.  **Locate Latest Snapshot:** Find the most recent valid snapshot file (e.g., `snapshot_seq_100500.bin`).
2.  **Load State:** `mmap` the snapshot directly into memory. This restores the Order Book to the exact state it was in at Sequence 100,500.
3.  **Locate WAL:** Open the WAL file and seek to Sequence 100,501.
4.  **Replay:** Feed the messages from 100,501 to `EOF` into the Match Engine.
5.  **Resume:** Once replay completes, open the network ports and accept new traffic.
