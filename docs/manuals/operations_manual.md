# Aquila Exchange Engine: Operations Manual

This manual provides the Site Reliability Engineering (SRE) and Operations teams with the procedures required to deploy, monitor, and recover the Aquila High-Frequency Trading Engine in a production environment.

Because the engine executes trades with strict sub-microsecond determinism, traditional operational tooling (e.g., standard out logging, HTTP health checks) is banned on the hot path. This manual explains the out-of-band operational tools designed specifically for this architecture.

---

## 1. Deployment & Configuration

### Bare-Metal Provisioning
The engine cannot be run in a Virtual Machine or Docker container in production. It requires direct access to physical hardware.
1. Mount dual-socket servers (e.g., AMD EPYC, Intel Xeon).
2. Configure BIOS for strict performance (disable Hyper-threading, disable C-States, lock frequency).
3. Mount the Linux kernel with `isolcpus` targeting Socket 0 cores.
4. Mount at least two PCIe Gen4 NVMe drives (one for WAL, one for Snapshots).

### Configuration (`production.ini`)
The engine is configured via a static `.ini` file loaded *only* at boot. Dynamic configuration reloading is not supported to avoid runtime branching overhead.

```ini
[Topology]
IngressCore=2
MatchingCore=4
PublisherCore=6
WalCore=1   # Socket 1

[Memory]
ArenaHugePagesSizeGB=4

[Network]
OuchTcpPort=5000
ItchMulticastIP=233.1.2.3
ItchMulticastPort=10000

[Storage]
WalPath=/mnt/nvme_wal/wal_live.bin
SnapshotPath=/mnt/nvme_snap/snapshot_eod.bin
```

---

## 2. Monitoring & Logging

To preserve nanosecond execution times, the engine does not perform string formatting or write to `stdout`/`stderr` during the trading day. 

### Telemetry (Wait-Free Histograms)
The matching core writes latency metrics (in CPU cycles via `rdtsc`) directly into a pre-allocated wait-free memory block.
An **Out-of-Band Python Agent** running on a non-isolated CPU core maps this memory region (read-only) and exports it to Prometheus/Grafana every 5 seconds.

### Audit Logging (Binary Tailing)
Logs are not written as text. The WAL (Write-Ahead Log) is the absolute source of truth. 
To monitor live trades, the `tail_wal.py` diagnostic script mounts the memory-mapped WAL in read-only mode and decodes the binary C++ structs into human-readable JSON on a background terminal.

---

## 3. Lifecycle Management

### Standard Daily Workflow
```mermaid
flowchart TD
    PreMarket["04:00 - Pre-Market Boot"] --> LoadSnap["Load Previous EOD Snapshot"]
    LoadSnap --> Listen["Bind Sockets (Reject Logins)"]
    Listen --> Open["09:30 - Market Open (Accept Logins)"]
    Open --> Trading["09:30 to 16:00 - Active Trading"]
    Trading --> Close["16:00 - Market Close (Disconnect Sessions)"]
    Close --> WriteSnap["16:05 - Generate EOD Snapshot"]
    WriteSnap --> Maintenance["16:15 - OS Maintenance / Upgrades"]
```

---

## 4. Snapshots & Write-Ahead Log (WAL)

The engine's state is fully represented by its Memory Arena. 

### The Write-Ahead Log (Intra-day)
Every mutation (Order In, Execution Out) is placed on the `SpscQueue(WAL)`. The `AsyncWalWriter` thread bundles these into 64KB blocks, calculates a CRC32 checksum, and issues a non-blocking Direct I/O write (`O_DIRECT`) to the NVMe drive.

### The Snapshot (End-of-Day)
Writing the entire 4GB Arena to disk during trading would stall the system. Instead, after Market Close, the engine performs a complete `msync()` of the memory space, generating `snapshot_eod.bin`. This acts as the compressed starting state for the next trading day.

---

## 5. Recovery & Disaster Scenarios

### Disaster Recovery: Mid-Day Power Loss
If the server suffers a hard power loss at 13:00 PM, the RAM is lost, but the NVMe WAL has safely captured all trades up to the millisecond of the crash.

**Recovery Procedure:**
1. Reboot the server.
2. Execute `./exchange_main --config production.ini --recover`.
3. **The Engine Boot Sequence:**
   - Loads the 04:00 AM Snapshot into RAM.
   - The `WalReplayer` reads `wal_live.bin`.
   - It rapidly replays all binary structs from 04:00 to 13:00 through the Matching Core at millions of messages per second.
   - If the final 64KB block in the WAL was corrupted mid-write, the CRC32 checksum will fail, and the block is safely truncated.
4. The Engine binds TCP sockets and resumes trading.

### State Recovery Diagram
```mermaid
flowchart LR
    DiskSnap["NVMe: snapshot_eod.bin"] --> Ram["RAM (Empty OrderBook)"]
    DiskWal["NVMe: wal_live.bin"] --> Replay["WalReplayer"]
    
    Ram -->|"Base State Loaded"| State1["State (04:00 AM)"]
    Replay -->|"Apply Historical Mutations"| State1
    
    State1 --> State2["Restored State (13:00 PM)"]
    State2 --> Open["Accept Client Reconnects"]
```

---

## 6. Upgrades & Version Compatibility

Because the WAL and Snapshots are binary memory dumps of C++ structs (`Order`, `PriceLevel`), changing the byte layout of these structs between versions will catastrophically break backward compatibility.

### Structural Versioning
If an upgrade requires adding a new field to a struct (e.g., adding `uint32_t flags` to `Order`), it constitutes a **Breaking Schema Change**.

**Upgrade Procedure (Schema Change):**
1. Do not attempt a mid-day upgrade. Wait for Market Close.
2. Run the old version of the engine through the End-of-Day cycle to generate `snapshot_old.bin`.
3. Use the offline migration utility:
   ```bash
   ./tools/migrate_snapshot --in snapshot_old.bin --out snapshot_new.bin --from-version 1 --to-version 2
   ```
4. Deploy the new engine binary.
5. The new engine boots using `snapshot_new.bin`.

### Protocol Versioning
If a client protocol updates (e.g., OUCH 4.2 to OUCH 5.0), the engine's internal memory layout is unaffected. The `OuchValidator` class handles the translation from the new wire format to the static internal C++ structs. These updates can be deployed directly without snapshot migration.

---

## 7. Maintenance

- **Log Rotation:** The engine does not rotate the active WAL file. SREs must manually archive `wal_live.bin` to `wal_YYYYMMDD.bin` during the overnight maintenance window before the 04:00 AM boot.
- **Hardware Scrubbing:** SSD/NVMe drives degrade under constant write pressure. It is recommended to perform manual `fstrim` commands during the overnight maintenance window, and cycle the physical NVMe WAL drives every 12 months to prevent cell exhaustion.
