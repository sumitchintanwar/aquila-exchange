# HFT Engine Production Runbooks

## Overview
This runbook covers critical operational procedures for the Aquila Exchange Engine, specifically focusing on handling hardware degradation, crash recovery, and performance anomalies in a Tier-1 HFT environment.

---

## 1. Crash Recovery & State Restoration

### Scenario: Hard Power Loss / OS Kernel Panic
If the trading server experiences an ungraceful shutdown, the Write-Ahead Log (WAL) ensures complete deterministic state recovery.

**Recovery Procedure:**
1. **Isolate Network**: Ensure the host's BGP routes are withdrawn to prevent inbound order flow from reaching the recovering process before state is synchronized.
2. **Verify WAL Integrity**: Run the `hft-recovery` CLI tool to validate the cryptographic CRC32 chains of the primary WAL and the Active-Active replica.
   ```bash
   ./hft-recovery --verify --wal /mnt/nvme0/wal.dat
   ```
3. **Execute Replay**: Launch the exchange engine in REPLAY mode. It will bypass network listeners and rapidly ingest the WAL into the `OrderBook` using the SPSC pipelines.
   ```bash
   ./exchange --mode replay --wal /mnt/nvme0/wal.dat --snapshot /mnt/nvme0/snapshot.latest
   ```
4. **Re-arm Network**: Once replay successfully completes (expected < 2 seconds for a 10GB WAL), the engine will transition to `LISTENING` state. Re-establish BGP routes.

---

## 2. Handling Storage Degradation (ENOSPC / EINTR)

### Scenario: NVMe Drive Fails or Fills Up (ENOSPC)
The `WalWriter` utilizes Userspace Block Gathering (bypassing `std::ofstream` overhead). In the event of a disk full error (`ENOSPC`) or an interrupted write (`EINTR`):

**System Behavior:**
- The background `Logger` thread will block and spin indefinitely, retrying the POSIX `write()` syscall.
- The `OrderBook` thread (Match Engine) will continue operating **uninterrupted** as long as the outbound SPSC queue to the Logger is not full.

**Operator Action:**
1. Check the `spsc_queue.hpp` fullness counters exposed via the `/metrics` prometheus endpoint.
2. If `logger_queue_size` approaches `capacity`, you have exactly **N microseconds** before the Match Engine blocks.
3. Immediately trigger a failover to the Active-Active standby replica and sever the primary's TCP sessions.
4. Hot-swap the NVMe drive or expand the LVM volume. The `Logger` thread will automatically succeed on its next retry loop once space is available, committing the buffered memory to disk.

---

## 3. Performance Troubleshooting

### Scenario: P99 Tail Latency Spikes Detected
If the Prometheus dashboards show periodic 50-200 microsecond latency spikes, DO NOT assume an algorithmic regression.

**Diagnostic Steps:**
1. **Check OS Context Switches**: The Matching Engine thread MUST be pinned to an isolated core. Verify using `perf sched`.
   ```bash
   perf sched record -- sleep 10 && perf sched latency
   ```
2. **Check SMI (System Management Interrupts)**: SMIs steal the core from the OS entirely. Check the BMC / iDRAC logs for thermal throttling or ECC memory scrubbing events.
3. **Run Hardware Counter Suite**: Execute the CI performance test suite with `--no-multiplex` to get an accurate FlameGraph of L1d misses and DTLB thrashing.
   ```bash
   hft-perf record --events L1-dcache-load-misses,dtlb_load_misses.miss_causes_a_walk -- ./test_stress
   ```

---

## 4. Upgrades & CI Deployments
The GitHub Actions CI pipeline enforces strict regression testing.
- A PR will be rejected automatically if the `hft-perf compare` tool detects a statistically significant degradation in cache utilization or throughput.
- Always review the `hardware_counter_analysis.md` before merging algorithmic changes to the Matching Engine or Allocator.
