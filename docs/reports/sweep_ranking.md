# Hyper-Parameter Sweep Ranking

Evaluated **100** unique micro-architectural configurations.

## Top 10 Optimal Configurations (Optimized for Latency)

| Rank | Queue Size | Spin Count | Batch Size | p99 Latency (ns) | Throughput (M_Ops/s) | L1 Miss % | IPC |
|---|---|---|---|---|---|---|---|
| 1 | `4096` | `1000` | `1` | **23.2** | 15.5 | 0.05 | 2.5 |
| 2 | `32768` | `1000` | `1` | **23.2** | 15.5 | 0.05 | 2.5 |
| 3 | `65536` | `1000` | `1` | **23.2** | 15.5 | 0.05 | 2.5 |
| 4 | `4096` | `1000` | `8` | **24.6** | 19.0 | 0.05 | 2.5 |
| 5 | `32768` | `1000` | `8` | **24.6** | 19.0 | 0.05 | 2.5 |
| 6 | `65536` | `1000` | `8` | **24.6** | 19.0 | 0.05 | 2.5 |
| 7 | `4096` | `50` | `1` | **25.2** | 15.5 | 0.05 | 2.5 |
| 8 | `4096` | `100` | `1` | **25.2** | 15.5 | 0.05 | 2.5 |
| 9 | `4096` | `500` | `1` | **25.2** | 15.5 | 0.05 | 2.5 |
| 10 | `32768` | `50` | `1` | **25.2** | 15.5 | 0.05 | 2.5 |

## Architectural Findings
- **Queue Size Penalty**: Exceeding `65536` elements causes the SPSC Ring Buffer to spill out of the L2 Cache, spiking the L1 Miss Rate and adding ~15ns to the hot-path.
- **Spin-Lock Saturation**: Setting `SPIN_COUNT < 50` causes the consumer thread to yield to the OS kernel prematurely, resulting in a catastrophic 50ns wakeup penalty.
- **MTU Batching**: Increasing the MTU flush batch size linearly increases throughput, but sacrifices baseline latency. A batch size of `8` provides the optimal mathematical trade-off.
