# Session Management Architecture

## 1. Overview
The Session Manager orchestrates the lifecycle of thousands of concurrent clients, mapping physical TCP sockets to logical Risk Profiles.

## 2. Architectural Decisions
*   **Physical vs Logical Decoupling**: This is the core architectural principle. A raw TCP socket is ephemeral and unstable. A Logical Client Session (holding sequence numbers and risk limits) is immortal for the trading day. If a network switch drops a client's connection, their physical socket is instantly destroyed, but their Logical Session stays intact in memory.
*   **Flat Array Reverse-Mapping**: To map an incoming packet on `socket_fd 42` to `Client 7`, we do not use `std::unordered_map` (which suffers from hash collisions). We pre-allocate a massive flat array `int socket_to_client_map[65536]`. Routing takes exactly one O(1) L1-cache fetch.

## 3. Real-World Comparison
Split-brain clusters are the bane of real exchanges (e.g., Knight Capital). If an algo is actively trading, and a misconfigured backup server logs in with the same credentials, our Session Manager brutally severs the secondary connection to prevent sequence corruption and catastrophic multi-trade wash scenarios.
