#!/usr/bin/env python3
"""
Reproducibility and Statistical Stability Pass for Aquila Exchange Benchmarks.
Runs critical benchmarks 5 times independently and computes:
- Mean
- StdDev
- Coefficient of Variation (CV %)
- Min / Max
"""

import subprocess
import re
import math
import statistics

RUNS = 5

def run_executable(cmd):
    proc = subprocess.run(cmd, shell=True, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"Command failed: {cmd}\n{proc.stderr}")
    return proc.stdout

def parse_e2e_output(stdout):
    # Extracts wire-to-wire p50, p90, p99, p99.9, and 5M burst tput
    w2w_block = stdout.split("Wire-to-Wire In-Memory Pipeline")[1]
    p50 = float(re.search(r"p50\s+(\d+\.\d+)\s+ns", w2w_block).group(1))
    p99 = float(re.search(r"p99\s+(\d+\.\d+)\s+ns", w2w_block).group(1))
    p999 = float(re.search(r"p99\.9\s+(\d+\.\d+)\s+ns", w2w_block).group(1))
    
    # 5M tier burst throughput
    tput_5m = float(re.search(r"5000000\s+(\d+)\s+", stdout).group(1)) / 1e6
    return {"p50_ns": p50, "p99_ns": p99, "p99.9_ns": p999, "tput_5m_mops": tput_5m}

def parse_thread_scaling_output(stdout):
    # 1 thread tput, 8 thread tput
    tput_1 = float(re.search(r"^1\s+\d+\s+(\d+\.\d+)", stdout, re.M).group(1))
    tput_8 = float(re.search(r"^8\s+\d+\s+(\d+\.\d+)", stdout, re.M).group(1))
    return {"tput_1t_mops": tput_1, "tput_8t_mops": tput_8}

def parse_order_mix_output(stdout):
    p50_prod = float(re.search(r"Order Mix: Production Mix.*?\bmedian \(p50\)\s+(\d+\.\d+)\s+ns", stdout, re.S).group(1))
    p99_prod = float(re.search(r"Order Mix: Production Mix.*?\bp99\s+(\d+\.\d+)\s+ns", stdout, re.S).group(1))
    return {"prod_mix_p50_ns": p50_prod, "prod_mix_p99_ns": p99_prod}

def compute_stats(values):
    mean_val = statistics.mean(values)
    stdev_val = statistics.stdev(values) if len(values) > 1 else 0.0
    cv_pct = (stdev_val / mean_val * 100.0) if mean_val > 0 else 0.0
    return {
        "mean": mean_val,
        "stdev": stdev_val,
        "cv_pct": cv_pct,
        "min": min(values),
        "max": max(values),
        "runs": values
    }

def main():
    print(f"===============================================================")
    print(f"  Aquila Exchange — Benchmark Reproducibility Validation Pass ")
    print(f"  {RUNS} Independent Consecutive Trials (Bare-Metal Linux)   ")
    print(f"===============================================================\n")

    e2e_data = {"p50_ns": [], "p99_ns": [], "p99.9_ns": [], "tput_5m_mops": []}
    thread_data = {"tput_1t_mops": [], "tput_8t_mops": []}
    mix_data = {"prod_mix_p50_ns": [], "prod_mix_p99_ns": []}

    for trial in range(1, RUNS + 1):
        print(f"Executing Trial {trial}/{RUNS}...")
        
        # 1. E2E Pipeline
        out_e2e = run_executable("./build_linux/benchmarks/bench_e2e_pipeline")
        metrics_e2e = parse_e2e_output(out_e2e)
        for k, v in metrics_e2e.items():
            e2e_data[k].append(v)

        # 2. Thread Scaling
        out_thr = run_executable("./build_linux/benchmarks/bench_thread_scaling")
        metrics_thr = parse_thread_scaling_output(out_thr)
        for k, v in metrics_thr.items():
            thread_data[k].append(v)

        # 3. Order Mix
        out_mix = run_executable("./build_linux/benchmarks/bench_order_mix")
        metrics_mix = parse_order_mix_output(out_mix)
        for k, v in metrics_mix.items():
            mix_data[k].append(v)

    all_metrics = {}
    all_metrics.update({f"E2E_{k}": compute_stats(v) for k, v in e2e_data.items()})
    all_metrics.update({f"Thread_{k}": compute_stats(v) for k, v in thread_data.items()})
    all_metrics.update({f"OrderMix_{k}": compute_stats(v) for k, v in mix_data.items()})

    print("\n" + "=" * 80)
    print(f"{'Metric':<28} | {'Trial 1':<8} | {'Trial 2':<8} | {'Trial 3':<8} | {'Trial 4':<8} | {'Trial 5':<8} | {'Mean':<8} | {'CV (%)':<7}")
    print("-" * 80)
    for name, s in all_metrics.items():
        runs_str = " | ".join(f"{v:<8.2f}" for v in s["runs"])
        print(f"{name:<28} | {runs_str} | {s['mean']:<8.2f} | {s['cv_pct']:<6.2f}%")
    print("=" * 80)

if __name__ == "__main__":
    main()
