# Linux Benchmark Environment Specification

This document provides the full hardware, operating system, kernel, compiler, and runtime configuration under which the Aquila Exchange benchmark suite was executed on native Linux.

---

## 1. Hardware Architecture

| Parameter | Specification | Source / Verification Method |
|---|---|---|
| **CPU Model** | 11th Gen Intel(R) Core(TM) i5-1135G7 @ 2.40GHz | `/proc/cpuinfo` `model name` |
| **Microarchitecture** | Intel Tiger Lake (10nm SuperFin, Family 6, Model 140, Stepping 1) | `lscpu` / CPUID |
| **Physical Cores** | 4 physical cores | `lscpu` / `/proc/cpuinfo` |
| **Logical Threads (SMT)** | 8 threads (Hyper-Threading active, SMT=1) | `/sys/devices/system/cpu/smt/active` |
| **Base Clock Frequency** | 2.419 GHz | `/proc/cpuinfo` `cpu MHz` |
| **L1 Data Cache** | 48 KB per core (8-way associative) | `lscpu -C` |
| **L1 Instruction Cache** | 32 KB per core (8-way associative) | `lscpu -C` |
| **L2 Unified Cache** | 1.25 MB per core | `lscpu -C` |
| **L3 Shared Cache (LLC)** | 8 MB shared non-inclusive | `lscpu -C` |
| **System Memory** | 32 GB DDR4 / LPDDR4x | `/proc/meminfo` `MemTotal` (31,837 MB) |
| **NUMA Topology** | Single Node (Node 0: CPUs 0-7, 31,837 MB) | `numactl --hardware` |

---

## 2. Operating System & Kernel

| Parameter | Specification | Verification Command |
|---|---|---|
| **Distribution** | Ubuntu 22.04.5 LTS (Jammy Jellyfish) | `lsb_release -ds` |
| **Kernel Version** | `6.8.0-90-generic` (x86_64) | `uname -r` |
| **Scheduler** | Completely Fair Scheduler (CFS) | Default Linux Kernel |
| **Huge Pages** | Disabled (`HugePages_Total: 0`) | `grep HugePages /proc/meminfo` |
| **PMU Access Mode** | Default restricted (`kernel.perf_event_paranoid = 2`) | `cat /proc/sys/kernel/perf_event_paranoid` |

---

## 3. Toolchain & Compilation Flags

| Parameter | Specification | Notes |
|---|---|---|
| **Compiler** | GNU C++ Compiler (`g++` / GCC 11.4.0) | `g++ (Ubuntu 11.4.0-1ubuntu1~22.04) 11.4.0` |
| **Build System** | CMake 3.22.1 + Ninja 1.10.1 | Non-interactive native build |
| **Build Type** | `Release` (`-DCMAKE_BUILD_TYPE=Release`) | Maximum optimization level |
| **Optimization Flags** | `-O3 -march=native -flto -DNDEBUG` | Native SIMD vectorization (AVX-512, AVX2, BMI2) |
| **C++ Standard** | `C++20` (`-std=c++20`) | Concepts, constexpr, bit manipulation |
| **Linker** | GNU `ld` with Link-Time Optimization (`-flto`) | Whole-program cross-module inlining |

---

## 4. Execution Isolation & Core Pinning

To eliminate context switches, scheduler migrations, and L1/L2 cache pollution from background OS tasks:

- **NUMA Pinning**: Execution is bound strictly to NUMA Node 0 memory allocations.
- **Physical Core Affinity**: Benchmarks were pinned to CPU Core 2 via `numactl --cpunodebind=0 --physcpubind=2` (or `taskset -c 2`).
- **CPU Scaling Governor**: Configured to `performance` mode to lock CPU p-states and eliminate frequency transition latency.

```bash
# Verify scaling governor
cat /sys/devices/system/cpu/cpu2/cpufreq/scaling_governor
# Expected output: performance

# Verify core execution
taskset -c 2 ./build_linux/benchmarks/bench_e2e_pipeline
```
