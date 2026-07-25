# Deterministic Market Simulator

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
