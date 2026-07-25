# Market Data Multicast Fabric

## 1. Overview
The Dissemination layer is responsible for taking the internal state changes from the Matching Engine and broadcasting them to the global market.

## 2. Architectural Decisions
*   **MTU-Aware Batching**: A single execution message might be 32 bytes, but IP/UDP headers add 28 bytes of overhead. Our Publisher aggregates multiple B-ITCH messages into a pre-allocated buffer and perfectly flushes to the NIC the exact nanosecond the payload hits 1472 bytes (the Ethernet MTU).
*   **Zero-Backpressure**: If a client's network is slow, TCP forces the sender to slow down. We explicitly reject TCP for live data. We broadcast over UDP Multicast. If the NIC hardware queue fills up, we intentionally drop packets to the floor. The Exchange must never slow down for a slow client.

## 3. Real-World Comparison
Nasdaq and NYSE utilize Layer-2 UDP Multicast to guarantee fairness. By hitting a Multicast switch (like Arista 7150), a single UDP packet is physically replicated at the hardware level and delivered simultaneously to all connected ports, ensuring no trader has a microsecond advantage over another.
