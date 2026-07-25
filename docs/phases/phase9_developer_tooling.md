# Design Document: Developer Tooling & Ergonomics (Phase 9)

**Status:** DRAFT
**Author:** Principal Software Engineer, DevEx & Infrastructure
**Audience:** All Engineering Staff

## 1. Executive Summary

In a high-stakes, low-latency environment, the ability to rapidly diagnose issues, safely test experimental features, and reproducibly benchmark code is as critical as the matching engine itself. This document defines the internal tooling ecosystem required to support the HFT development lifecycle.

---

## 2. The Command Line Interface (CLI) Ecosystem

We avoid monolithic GUI tools in favor of composable, scriptable CLI utilities built in C++ (for performance-critical parsing) and Python (for orchestration).

### 2.1 The `exchange-replay` Tool
This is the most heavily used tool in the company. It allows developers to feed PCAP or WAL files into a local build of the engine.

```bash
# Replay a specific symbol's traffic from 09:30:00 to 09:35:00
exchange-replay --pcap /mnt/nas/capture_20231027.pcap \
                --symbol AAPL \
                --start-time 09:30:00 \
                --end-time 09:35:00 \
                --dump-state-at-end
```

**Key Features:**
*   **Deterministic Emulation:** Replaces the network polling layer with a file reader, feeding messages to the core exactly as they appeared on the wire.
*   **State Inspection:** Can pause execution at a specific sequence number and dump the entire Order Book state (all bids/asks) to JSON or a terminal UI.

### 2.2 The `itch-dump` and `ouch-dump` Tools
Binary protocols are unreadable by humans. We provide lightning-fast parsers to convert binary logs to structured text.

```bash
# Find all trades executed by Firm ID 'JANE' greater than 1000 shares
itch-dump /data/itch_log.bin | jq 'select(.type == "Trade" and .firm == "JANE" and .shares > 1000)'
```
*   *Implementation:* These tools are built using the exact same zero-copy parser structs used in the Gateway, ensuring 100% fidelity.

---

## 3. Configuration & Feature Flags

Dynamic memory allocation is banned in the critical path, which means we cannot parse JSON configuration files or query databases while trading.

### 3.1 Compile-Time vs. Run-Time Configuration
*   **Compile-Time (Templates/constexpr):** Maximum capacities (max orders, max symbols), cache line sizes, and struct padding are strictly compile-time to allow the compiler to unroll loops and inline aggressively.
*   **Run-Time (mmap / Shared Memory):** Risk limits (max order size), fee schedules, and symbol states (Trading/Halted) must be mutable during the day.

### 3.2 The Shared Memory Control Plane
We use a separate, low-priority "Control Thread".
1.  The Control Thread parses configuration changes (e.g., from a REST API or Redis pub/sub).
2.  It writes the updated configuration into a shared memory segment (shm).
3.  The Match Engine reads from this shared memory segment using atomic reads (or a lock-free RCU-like pattern) to apply the configuration without blocking.

### 3.3 Zero-Overhead Feature Flags
We use feature flags for A/B testing new algorithms (e.g., a new queue-jumping detection heuristic).
A traditional `if (feature_flag_enabled)` branch costs cycles. We utilize **Linux Static Keys** (similar to `jump_label` in the kernel) implemented in user-space via self-modifying code.

When a feature is disabled, the code executes a direct `NOP` (No Operation). When enabled, the Control Thread overwrites the `NOP` with a `JMP` instruction, patching the running binary. This guarantees zero branch prediction overhead for disabled features.

---

## 4. Build Profiles & Compiler Toolchains

The compiler is our most important tool. We strictly control the toolchain (e.g., Clang 16+ or GCC 12+) and compilation flags.

### 4.1 CMake Build Profiles

1.  **`Debug`:**
    *   `-O0 -g3`
    *   `AddressSanitizer` (ASan) and `UndefinedBehaviorSanitizer` (UBSan) enabled.
    *   All internal invariants (Phase 2) are asserted.
    *   *Use:* Local development, unit testing.
2.  **`Release`:**
    *   `-O3 -march=native -flto` (Link Time Optimization).
    *   `-DNDEBUG` (Assertions completely stripped).
    *   Frame pointers omitted (`-fomit-frame-pointer`).
    *   *Use:* Production deployment.
3.  **`RelWithDebInfo` / `Profiler`:**
    *   `-O3 -march=native -fno-omit-frame-pointer -g`
    *   Retains frame pointers to allow `perf record` to accurately walk the call stack without debug symbols altering the instruction layout.
    *   *Use:* Hardware Lab benchmarking, Performance tuning.

### 4.2 Profile-Guided Optimization (PGO)
We feed real production PCAP files into the engine during the compilation phase. The compiler records which branches are taken and which functions are hot, and recompiles the binary optimized explicitly for that specific traffic pattern.
