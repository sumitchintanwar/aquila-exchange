# Sequence Recovery Architecture

## 1. Overview
Because Market Data is broadcast over lossy UDP Multicast, clients must have a mechanism to repair sequence gaps.

## 2. Architectural Decisions
*   **TCP Gap Fill Hydration**: If a client detects a sequence gap, they buffer all incoming live UDP traffic, connect to our TCP Gap Fill server, request the missing sequence (e.g., 500-510), apply it, and then recursively drain their UDP buffer to catch up to live time.
*   **Snapshot Synchronization (Late Joiner)**: If the gap is massive (e.g., > 10,000 packets), the client must download a binary Snapshot. They buffer live UDP packets during the download, then instantly discard any buffered packet whose sequence is older than the `Snapshot_Sequence_Number`.

## 3. Real-World Comparison
Tier-1 exchanges utilize the exact same dual-feed approach (Feed A / Feed B). Clients are expected to arbitrate between the feeds in FPGA hardware. If both feeds drop a packet, they rely on TCP Gap Fill (MoldUDP64) or SoupBinTCP snapshot recovery, exactly as modeled in our architecture.
