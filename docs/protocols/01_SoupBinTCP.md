# SoupBinTCP Architecture

## 1. Overview
SoupBinTCP is a lightweight, asynchronous session-layer protocol designed by Nasdaq. It acts as the TCP wrapper for higher-level application protocols (like OUCH and ITCH), handling authentication, sequence tracking, and dead-peer detection.

## 2. Architectural Decisions
*   **Zero-Allocation Parsing**: The parser processes bytes directly from the NIC DMA buffer. There are no `std::string` copies or heap allocations.
*   **The 3000ms Heartbeat Guillotine**: Real exchanges cannot rely on OS-level TCP Keepalives, which can take two hours to trigger. Our implementation enforces the SoupBinTCP 1000ms heartbeat standard. If a socket goes dark for 3000ms, the engine brutally severs the connection to protect the market from stale liquidity.

## 3. Real-World Comparison
Compared to FIX (Financial Information eXchange), SoupBinTCP is an order of magnitude faster. FIX relies on verbose, tag=value ASCII encoding (e.g., `8=FIX.4.2|9=120|35=D|...`), which destroys CPU branch predictors and incurs massive parsing overhead. SoupBinTCP utilizes static binary headers (Length + Packet Type), allowing the exchange to route messages in single-digit nanoseconds.
