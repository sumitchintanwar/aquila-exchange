# Aquila Exchange Engine: Benchmarking Handbook

Benchmarking a sub-microsecond trading engine is fundamentally different from profiling standard web applications. When code executes in `< 300ns`, the overhead of the measurement tool itself can drastically alter the results (the Observer Effect).

This handbook details the hardware configurations, kernel tuning, and compiler flags required to generate scientifically valid latency measurements.

---

## 1. Hardware & Kernel Configuration

To achieve deterministic measurements, the Operating System must be violently prevented from interfering with the benchmarking threads. 

### BIOS / UEFI Requirements
- **Disable Hyper-threading (SMT):** Two logical threads sharing one physical core will compete for L1 cache space and execution ports, introducing massive latency variance.
- **Disable C-States:** Sleep states (C1E, C6) take microseconds to wake from. The CPU must be locked in the C0 state.
- **Disable Turbo Boost:** While higher clock speeds are desirable in production, variable clock speeds make benchmarking mathematically impossible. Lock the CPU to its base frequency.

### Kernel Configuration (Grub Parameters)
The Linux kernel must be booted with aggressive tuning parameters:
```bash
# Example /etc/default/grub addition:
GRUB_CMDLINE_LINUX_DEFAULT="isolcpus=2-7 nohz_full=2-7 rcu_nocbs=2-7 processor.max_cstate=1 intel_idle.max_cstate=0"
```
- **`isolcpus=2-7`**: Prevents the OS scheduler from assigning generic user-space processes to Cores 2 through 7.
- **`nohz_full=2-7`**: Disables the OS scheduler's tick timer on those cores, preventing microsecond interruptions.

---

## 2. Memory Topologies

### NUMA Strictness
Memory access speed depends entirely on physical proximity.
When running benchmarks, you must explicitly bind the benchmark process to the physical socket where its memory resides using `numactl`.
```bash
# Bind execution and memory allocation strictly to Socket 0
numactl --cpunodebind=0 --membind=0 ./build/benchmarks/micro/bench_orderbook
```

### Huge Pages
To benchmark true algorithm performance without Virtual Memory penalty, Huge Pages must be mounted.
- Configure kernel to allocate 1GB pages: `default_hugepagesz=1G hugepagesz=1G hugepages=16`
- The benchmarking suite will map its `Arena` allocator over these pages, reducing Translation Lookaside Buffer (TLB) misses to zero.

---

## 3. Compiler Flags

You must compile the benchmarking suite with maximum aggression. Do not benchmark Debug builds.

```bash
cmake -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS="-O3 -march=native -flto -DNDEBUG" ..
```
- **`-O3`**: Enables aggressive loop unrolling and inlining.
- **`-march=native`**: Allows the compiler to generate specialized SIMD (AVX2/AVX-512) instructions specific to the exact CPU running the benchmark.
- **`-flto`**: Link-Time Optimization allows the compiler to inline function calls across different translation units (e.g., inlining the network layer directly into the matching core).

---

## 4. How the Benchmarks Work

### Microbenchmarks (Google Benchmark)
Located in `benchmarks/micro/`, these tests isolate individual algorithms (e.g., parsing a protocol packet, inserting an order). 
Google Benchmark runs the target function iteratively until statistical significance is achieved.

### Soak Tests (HDR Histograms)
Located in `benchmarks/soak/`, these simulate a full trading day. Instead of statistical averages, they capture every single event's latency into an HDR (High Dynamic Range) Histogram. This allows us to chart the exact distribution of latency across tens of millions of iterations.

---

## 5. Avoiding Measurement Bias

- **Instruction Cache Warmup:** The first few iterations of any loop will incur L1-I (Instruction Cache) misses as code is fetched from RAM. Google Benchmark automatically runs warmup iterations before starting the timer.
- **Dead Code Elimination:** Compilers are exceptionally smart. If you benchmark a function but never use its output, the compiler will delete the function call entirely (`0ns` latency). 
  - **Solution:** Wrap outputs in `benchmark::DoNotOptimize(result);`.
- **Clock Overhead:** Calling `std::chrono::high_resolution_clock::now()` requires a kernel VDSO lookup (~15ns). 
  - **Solution:** Rely strictly on inline assembly `__rdtsc()` (Time Stamp Counter) which executes in < 2ns.

---

## 6. Interpreting Results

In High-Frequency Trading, average (mean) latency is a useless metric. 
If your engine processes 99 orders in 10ns, but the 100th order takes 5,000ns (because of a cache miss), your algorithm is broken.

When evaluating benchmarks, focus exclusively on the **Tail Latency**:
- **p50 (Median):** The normal execution path.
- **p99:** The path when a minor L2 cache miss occurs.
- **p99.99:** The absolute worst-case scenario. This dictates your true performance. Optimization efforts must focus on dragging the p99.99 curve down, even if it slightly increases the p50 curve.

---

## 7. Benchmarking Workflows

### Benchmark Execution Workflow
```mermaid
flowchart TD
    Build["Compile (-O3 -march=native)"] --> Isol["Verify OS isolcpus"]
    Isol --> Numa["Bind Process via numactl"]
    
    Numa --> Warmup["Execute Warmup Iterations (L1 Cache Fill)"]
    Warmup --> Run["Execute Hot Loop (1,000,000+ Iterations)"]
    
    Run --> Opt["benchmark::DoNotOptimize(results)"]
    Opt --> Clobber["benchmark::ClobberMemory()"]
    Clobber --> Stop["Stop rdtsc Timer"]
    
    Stop --> Report["Generate HDR Histogram"]
```

### Pull Request Regression Pipeline
```mermaid
flowchart LR
    Dev["Developer Submits PR"] --> Base["Run Benchmark on Main Branch"]
    Base --> PRRun["Run Benchmark on PR Branch"]
    
    PRRun --> Compare["Calculate Delta (Nanoseconds)"]
    
    Compare --> Eval{"Delta > +5ns?"}
    Eval -- Yes --> Reject["Reject PR (Latency Regression)"]
    Eval -- No --> Accept["Approve PR"]
```
