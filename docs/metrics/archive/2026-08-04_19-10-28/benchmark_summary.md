# Bare-Metal Benchmark Summary (Linux)

**Execution Time**: 330.13s
**Total Executables**: 14
**Passed**: 13
**Failed**: 1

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
| `bench_failure_recovery` | PASS | 2.86 | Execution successful |
| `bench_longduration` | PASS | 133.81 | Execution successful |
| `bench_differential` | PASS | 30.23 | Execution successful |
| `bench_snapshot_detailed` | PASS | 0.10 | Execution successful |
| `bench_order_mix` | PASS | 0.18 | Execution successful |
| `bench_depth_scaling` | PASS | 0.04 | Execution successful |
| `bench_e2e_pipeline` | FAIL | 0.09 | Non-zero exit code (-6) |
| `bench_recovery_detailed` | PASS | 14.75 | Execution successful |
| `bench_symbol_scaling` | PASS | 7.34 | Execution successful |
| `bench_wal_detailed` | PASS | 136.42 | Execution successful |
| `bench_cache_behavior` | PASS | 0.07 | Execution successful |
| `bench_thread_scaling` | PASS | 0.95 | Execution successful |
| `bench_regression_runner` | PASS | 2.08 | Execution successful |
| `bench_network_proto` | PASS | 0.94 | Execution successful |
