# B-ITCH (Market Data Dissemination) Architecture

## 1. Overview
B-ITCH is our outbound market data protocol, modeled after Nasdaq ITCH 5.0. It broadcasts deterministic state changes (Add Order, Execute Order, Delete Order) to the public market.

## 2. Architectural Decisions
*   **Big-Endian Network Byte Order**: While internal x86 systems operate in Little-Endian, B-ITCH strictly mandates Big-Endian for network transmission. Our architecture relies on intrinsic compiler commands (`__builtin_bswap32`) to achieve zero-latency byte swapping.
*   **Delta-Only State**: B-ITCH does not broadcast the entire OrderBook. It broadcasts incremental deltas (e.g., `Order 12345 executed 100 shares`). This minimizes bandwidth, forcing the client to construct and maintain their own local copy of the OrderBook.

## 3. Real-World Comparison
Tier-1 exchanges utilize ITCH-style protocols because they guarantee transparency. Every market participant receives the exact same execution message at the exact same nanosecond. Our B-ITCH implementation mirrors the Nasdaq data types down to the byte, ensuring realistic load testing.
