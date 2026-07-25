# Pre-Trade Risk Gateway (SEC 15c3-5)

## 1. Overview
Under SEC Rule 15c3-5, exchanges and prime brokers must enforce strict risk limits before an order touches the market. Our Pre-Trade Risk Gateway executes 8 distinct validations on every inbound B-OUCH order.

## 2. Architectural Decisions
*   **The 30ns Budget**: The entire Risk Matrix operates inline on the socket parsing thread. Passing the order to a separate "Risk Thread" would incur a 300ns L3 cache transfer penalty, which is unacceptable.
*   **L1-Cached Matrix**: All Static Limits (Max Shares, Authorized Symbols) are packed into an `alignas(64)` C-style struct, guaranteeing O(1) validation with zero false-sharing cache penalties.
*   **Zero-Float Token Bucket**: Order rate limits are enforced via a lock-free Token Bucket that uses raw `RDTSC` hardware clock ticks and integer math (no floating point) to throttle malicious algorithms.

## 3. Real-World Comparison
A malfunctioning algo can bankrupt a firm in minutes (e.g., the 2012 Knight Capital glitch, costing $440M in 45 minutes). Real-world Risk Gateways must act as absolute shields. Our Duplicate Token tracking via Temporal Bloom Filters specifically defends against algorithmic runaway loops.
