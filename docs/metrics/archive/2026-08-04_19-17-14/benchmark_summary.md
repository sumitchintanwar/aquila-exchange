# Bare-Metal Benchmark Summary (Linux)

**Execution Time**: 404.74s
**Total Executables**: 14
**Passed**: 10
**Failed**: 4

## Hardware Context
| Property | Value |
|---|---|
| OS | Ubuntu 22.04.5 LTS |
| Kernel | 6.8.0-90-generic |
| CPU | 11th Gen Intel(R) Core(TM) i5-1135G7 @ 2.40GHz |
| Compiler | Ubuntu clang version 14.0.0-1ubuntu1.1 |

## Execution Details
| Benchmark | Status | Duration (s) | Reason |
|---|---|---|---|
| `bench_failure_recovery` | PASS | 2.42 | Execution successful |
| `bench_longduration` | PASS | 169.63 | Execution successful |
| `bench_differential` | PASS | 33.19 | Execution successful |
| `bench_snapshot_detailed` | PASS | 0.10 | Execution successful |
| `bench_order_mix` | PASS | 0.18 | Execution successful |
| `bench_depth_scaling` | PASS | 0.04 | Execution successful |
| `bench_e2e_pipeline` | PASS | 1.89 | Execution successful |
| `bench_recovery_detailed` | PASS | 11.87 | Execution successful |
| `bench_symbol_scaling` | PASS | 10.91 | Execution successful |
| `bench_wal_detailed` | PASS | 174.35 | Execution successful |
| `bench_cache_behavior` | FAIL | 0.00 | Non-zero exit code (1) |
| `bench_thread_scaling` | FAIL | 0.00 | Non-zero exit code (1) |
| `bench_regression_runner` | FAIL | 0.00 | Non-zero exit code (1) |
| `bench_network_proto` | FAIL | 0.00 | Non-zero exit code (1) |
