import os

def write_doc(path, content):
    with open(path, "w") as f:
        f.write(content)

def main():
    doc_dir = r"e:\Sumit Codes\Season\DE_SHAW\High-Frequency-Trading-Exchange-Engine-main\docs\architecture"
    os.makedirs(doc_dir, exist_ok=True)

    # 01 SoupBinTCP
    content_soup = """# SoupBinTCP Architecture

## 1. Overview
SoupBinTCP is a lightweight, asynchronous session-layer protocol designed by Nasdaq. It acts as the TCP wrapper for higher-level application protocols (like OUCH and ITCH), handling authentication, sequence tracking, and dead-peer detection.

## 2. Architectural Decisions
*   **Zero-Allocation Parsing**: The parser processes bytes directly from the NIC DMA buffer. There are no `std::string` copies or heap allocations.
*   **The 3000ms Heartbeat Guillotine**: Real exchanges cannot rely on OS-level TCP Keepalives, which can take two hours to trigger. Our implementation enforces the SoupBinTCP 1000ms heartbeat standard. If a socket goes dark for 3000ms, the engine brutally severs the connection to protect the market from stale liquidity.

## 3. Real-World Comparison
Compared to FIX (Financial Information eXchange), SoupBinTCP is an order of magnitude faster. FIX relies on verbose, tag=value ASCII encoding (e.g., `8=FIX.4.2|9=120|35=D|...`), which destroys CPU branch predictors and incurs massive parsing overhead. SoupBinTCP utilizes static binary headers (Length + Packet Type), allowing the exchange to route messages in single-digit nanoseconds.
"""
    write_doc(os.path.join(doc_dir, "01_SoupBinTCP.md"), content_soup)

    # 02 B-OUCH
    content_ouch = """# B-OUCH (Binary Order Entry) Architecture

## 1. Overview
B-OUCH is our proprietary, binary-only inbound order entry protocol, inspired by Nasdaq OUCH 5.0. It is designed for one singular purpose: injecting Limit Orders into the Matching Engine with the absolute lowest possible latency.

## 2. Architectural Decisions
*   **Hardware Checksumming**: To prevent memory corruption or malicious payloads, every B-OUCH payload ends with a CRC32c checksum. This is validated using the CPU's SSE4.2 `_mm_crc32_u64` hardware instruction, costing less than 1 nanosecond.
*   **Struct Alignment (`#pragma pack(1)`)**: The B-OUCH struct disables compiler padding. The wire format perfectly maps to the C++ memory layout, allowing the parser to simply `reinterpret_cast` the incoming byte array directly into an `EnterOrder` struct. Zero parsing overhead.
*   **Fixed Width Only**: Strings (like the `OrderToken`) are strictly fixed-width 14-byte arrays. There are no variable-length fields, eliminating branching and loop conditions on the hot path.

## 3. Real-World Comparison
Nasdaq OUCH dominates the high-frequency trading landscape because it is completely asynchronous. Unlike FIX, OUCH does not force the client to wait for a synchronous acknowledgement before sending the next order. This allows HFT algorithms to pipeline thousands of orders in-flight. Our B-OUCH implementation perfectly replicates this pipelining architecture.
"""
    write_doc(os.path.join(doc_dir, "02_B_OUCH.md"), content_ouch)

    # 03 B-ITCH
    content_itch = """# B-ITCH (Market Data Dissemination) Architecture

## 1. Overview
B-ITCH is our outbound market data protocol, modeled after Nasdaq ITCH 5.0. It broadcasts deterministic state changes (Add Order, Execute Order, Delete Order) to the public market.

## 2. Architectural Decisions
*   **Big-Endian Network Byte Order**: While internal x86 systems operate in Little-Endian, B-ITCH strictly mandates Big-Endian for network transmission. Our architecture relies on intrinsic compiler commands (`__builtin_bswap32`) to achieve zero-latency byte swapping.
*   **Delta-Only State**: B-ITCH does not broadcast the entire OrderBook. It broadcasts incremental deltas (e.g., `Order 12345 executed 100 shares`). This minimizes bandwidth, forcing the client to construct and maintain their own local copy of the OrderBook.

## 3. Real-World Comparison
Tier-1 exchanges utilize ITCH-style protocols because they guarantee transparency. Every market participant receives the exact same execution message at the exact same nanosecond. Our B-ITCH implementation mirrors the Nasdaq data types down to the byte, ensuring realistic load testing.
"""
    write_doc(os.path.join(doc_dir, "03_B_ITCH.md"), content_itch)

    # 04 Session Management
    content_session = """# Session Management Architecture

## 1. Overview
The Session Manager orchestrates the lifecycle of thousands of concurrent clients, mapping physical TCP sockets to logical Risk Profiles.

## 2. Architectural Decisions
*   **Physical vs Logical Decoupling**: This is the core architectural principle. A raw TCP socket is ephemeral and unstable. A Logical Client Session (holding sequence numbers and risk limits) is immortal for the trading day. If a network switch drops a client's connection, their physical socket is instantly destroyed, but their Logical Session stays intact in memory.
*   **Flat Array Reverse-Mapping**: To map an incoming packet on `socket_fd 42` to `Client 7`, we do not use `std::unordered_map` (which suffers from hash collisions). We pre-allocate a massive flat array `int socket_to_client_map[65536]`. Routing takes exactly one O(1) L1-cache fetch.

## 3. Real-World Comparison
Split-brain clusters are the bane of real exchanges (e.g., Knight Capital). If an algo is actively trading, and a misconfigured backup server logs in with the same credentials, our Session Manager brutally severs the secondary connection to prevent sequence corruption and catastrophic multi-trade wash scenarios.
"""
    write_doc(os.path.join(doc_dir, "04_Session_Management.md"), content_session)

    # 05 Market Data Dissemination
    content_md = """# Market Data Multicast Fabric

## 1. Overview
The Dissemination layer is responsible for taking the internal state changes from the Matching Engine and broadcasting them to the global market.

## 2. Architectural Decisions
*   **MTU-Aware Batching**: A single execution message might be 32 bytes, but IP/UDP headers add 28 bytes of overhead. Our Publisher aggregates multiple B-ITCH messages into a pre-allocated buffer and perfectly flushes to the NIC the exact nanosecond the payload hits 1472 bytes (the Ethernet MTU).
*   **Zero-Backpressure**: If a client's network is slow, TCP forces the sender to slow down. We explicitly reject TCP for live data. We broadcast over UDP Multicast. If the NIC hardware queue fills up, we intentionally drop packets to the floor. The Exchange must never slow down for a slow client.

## 3. Real-World Comparison
Nasdaq and NYSE utilize Layer-2 UDP Multicast to guarantee fairness. By hitting a Multicast switch (like Arista 7150), a single UDP packet is physically replicated at the hardware level and delivered simultaneously to all connected ports, ensuring no trader has a microsecond advantage over another.
"""
    write_doc(os.path.join(doc_dir, "05_Market_Data_Dissemination.md"), content_md)

    # 06 Pre-Trade Risk
    content_risk = """# Pre-Trade Risk Gateway (SEC 15c3-5)

## 1. Overview
Under SEC Rule 15c3-5, exchanges and prime brokers must enforce strict risk limits before an order touches the market. Our Pre-Trade Risk Gateway executes 8 distinct validations on every inbound B-OUCH order.

## 2. Architectural Decisions
*   **The 30ns Budget**: The entire Risk Matrix operates inline on the socket parsing thread. Passing the order to a separate "Risk Thread" would incur a 300ns L3 cache transfer penalty, which is unacceptable.
*   **L1-Cached Matrix**: All Static Limits (Max Shares, Authorized Symbols) are packed into an `alignas(64)` C-style struct, guaranteeing O(1) validation with zero false-sharing cache penalties.
*   **Zero-Float Token Bucket**: Order rate limits are enforced via a lock-free Token Bucket that uses raw `RDTSC` hardware clock ticks and integer math (no floating point) to throttle malicious algorithms.

## 3. Real-World Comparison
A malfunctioning algo can bankrupt a firm in minutes (e.g., the 2012 Knight Capital glitch, costing $440M in 45 minutes). Real-world Risk Gateways must act as absolute shields. Our Duplicate Token tracking via Temporal Bloom Filters specifically defends against algorithmic runaway loops.
"""
    write_doc(os.path.join(doc_dir, "06_Pre_Trade_Risk.md"), content_risk)

    # 07 Recovery Protocols
    content_recovery = """# Sequence Recovery Architecture

## 1. Overview
Because Market Data is broadcast over lossy UDP Multicast, clients must have a mechanism to repair sequence gaps.

## 2. Architectural Decisions
*   **TCP Gap Fill Hydration**: If a client detects a sequence gap, they buffer all incoming live UDP traffic, connect to our TCP Gap Fill server, request the missing sequence (e.g., 500-510), apply it, and then recursively drain their UDP buffer to catch up to live time.
*   **Snapshot Synchronization (Late Joiner)**: If the gap is massive (e.g., > 10,000 packets), the client must download a binary Snapshot. They buffer live UDP packets during the download, then instantly discard any buffered packet whose sequence is older than the `Snapshot_Sequence_Number`.

## 3. Real-World Comparison
Tier-1 exchanges utilize the exact same dual-feed approach (Feed A / Feed B). Clients are expected to arbitrate between the feeds in FPGA hardware. If both feeds drop a packet, they rely on TCP Gap Fill (MoldUDP64) or SoupBinTCP snapshot recovery, exactly as modeled in our architecture.
"""
    write_doc(os.path.join(doc_dir, "07_Recovery_Protocols.md"), content_recovery)

    # 08 Simulator
    content_sim = """# Deterministic Market Simulator

## 1. Overview
To prove the structural integrity of the Exchange under extreme conditions, we built an agent-based synthetic market generator capable of generating billions of realistic B-OUCH orders.

## 2. Architectural Decisions
*   **Stochastic Market Physics**: The "True Price" of a synthetic asset evolves via Geometric Brownian Motion (GBM). We inject Hawkes Point Processes to synthetically trigger massive Volatility Spikes (Flash Crashes) and observe the Engine's behavior.
*   **Autonomous Agents**: 
    *   **Market Makers**: Provide liquidity, but aggressively cancel during Hawkes bursts.
    *   **HFT Snipers**: Wait dormant, then sweep the OrderBook with massive IOC orders during volatility.
    *   **Noise Traders**: Fire Poisson-distributed random orders to massively fragment the memory allocators.
*   **Absolute Determinism**: The entire simulation is locked to a single `std::mt19937_64` RNG seed, ensuring all crashes are 100% reproducible.

## 3. Real-World Comparison
Proprietary trading firms (like Tier-1 Market Makers and Tier-1 Market Makers) rely on highly sophisticated stochastic simulators to backtest algorithms before risking capital. By embedding this capability directly into the Exchange repository, we guarantee the Engine can withstand real-world Tier-1 market micro-structure.
"""
    write_doc(os.path.join(doc_dir, "08_Exchange_Simulator.md"), content_sim)

    print(f"Successfully generated 8 Architectural Manual chapters in {doc_dir}")

if __name__ == "__main__":
    main()
