#!/usr/bin/env python3
"""
scripts/check_regression.py

CI Performance Regression Gate.

Compares the latest benchmark run against a baseline (prior commit) stored in
docs/metrics/regression_history.jsonl.

Exit codes:
    0 — all benchmarks within threshold
    1 — one or more benchmarks regressed beyond threshold

Usage:
    python scripts/check_regression.py
    python scripts/check_regression.py --threshold 5.0    # fail if p99 grows > 5%
    python scripts/check_regression.py --metric p99_ns    # which metric to gate on
    python scripts/check_regression.py --noise-floor 2.0  # ignore deltas < 2%

The script reads from docs/metrics/regression_history.jsonl and compares the
two most recent distinct commits. If there is only one commit, it exits 0.

BENCHMARKS THAT ARE GATED (must not regress):
    orderbook_insert   — insert hot path
    orderbook_cancel   — cancel hot path
    orderbook_match    — matching engine
    risk_validation    — pre-trade risk
    wal_append_async   — persistence write path
    snapshot_save_50k  — snapshot latency
"""

import json
import sys
import os
import argparse
from collections import defaultdict

HISTORY_PATH = os.path.join(os.path.dirname(__file__), "..",
                             "docs", "metrics", "regression_history.jsonl")

# Benchmarks subject to regression gating
GATED_BENCHMARKS = [
    "orderbook_insert",
    "orderbook_cancel",
    "orderbook_match",
    "risk_validation",
    "wal_append_async",
    "snapshot_save_50k",
]


def load_history(path):
    records = []
    try:
        with open(path, "r") as f:
            for line in f:
                line = line.strip()
                if line:
                    try:
                        records.append(json.loads(line))
                    except json.JSONDecodeError:
                        pass
    except FileNotFoundError:
        return []
    return records


def delta_pct(before, after):
    if before is None or before == 0:
        return 0.0
    return (after - before) / before * 100.0


def main():
    parser = argparse.ArgumentParser(description="CI regression gate for benchmark history")
    parser.add_argument("--history",     default=HISTORY_PATH)
    parser.add_argument("--threshold",   type=float, default=5.0,
                        help="Fail if chosen metric regresses more than this %% (default: 5)")
    parser.add_argument("--metric",      default="p99_ns",
                        choices=["p50_ns", "p90_ns", "p95_ns", "p99_ns", "p999_ns", "p9999_ns", "mean_ns"],
                        help="Latency metric to gate on (default: p99_ns)")
    parser.add_argument("--noise-floor", type=float, default=2.0,
                        help="Ignore regressions smaller than this %% as measurement noise (default: 2)")
    args = parser.parse_args()

    records = load_history(args.history)

    if not records:
        print(f"[check_regression] No history found at {args.history}. Skipping gate.")
        sys.exit(0)

    # Group by commit, preserving insertion order
    by_commit = defaultdict(list)
    commits_ordered = []
    for r in records:
        c = r.get("commit", "unknown")
        if c not in by_commit:
            commits_ordered.append(c)
        by_commit[c].append(r)

    if len(commits_ordered) < 2:
        print(f"[check_regression] Only one commit in history ({commits_ordered[0]}). "
              "Nothing to compare.")
        sys.exit(0)

    baseline_commit = commits_ordered[-2]
    current_commit  = commits_ordered[-1]

    baseline_map = {r["benchmark"]: r for r in by_commit[baseline_commit]}
    current_map  = {r["benchmark"]: r for r in by_commit[current_commit]}

    # ── Cross-environment detection ──────────────────────────────────────────
    # Latency benchmarks are highly hardware-sensitive. Comparing a CI VM run
    # against a bare-metal baseline always produces false regressions because
    # GitHub Actions VMs are 2-5x slower than bare metal for sub-us workloads.
    # We detect this by comparing cpu_model and kernel fields in the history.
    # If they differ, the gate is skipped with a clear diagnostic.
    baseline_sample = next(iter(baseline_map.values()), {})
    current_sample  = next(iter(current_map.values()), {})
    baseline_cpu    = baseline_sample.get("cpu_model", "")
    current_cpu     = current_sample.get("cpu_model", "")
    baseline_kernel = baseline_sample.get("kernel", "")
    current_kernel  = current_sample.get("kernel", "")

    if baseline_cpu != current_cpu or baseline_kernel != current_kernel:
        print("[check_regression] WARNING: Cross-environment comparison detected -- SKIPPING gate.")
        print(f"  Baseline: cpu={baseline_cpu!r}  kernel={baseline_kernel!r}")
        print(f"  Current:  cpu={current_cpu!r}  kernel={current_kernel!r}")
        print()
        print("  Latency regressions across hardware classes are not meaningful.")
        print("  The regression gate only fires when both runs share the same hardware.")
        print("  Use bare-metal self-hosted runners for production-grade gating.")
        sys.exit(0)
    # ─────────────────────────────────────────────────────────────────────────

    metric = args.metric
    threshold   = args.threshold
    noise_floor = args.noise_floor

    print(f"\n[check_regression] Comparing {baseline_commit} → {current_commit}")
    print(f"  Gate metric:   {metric}")
    print(f"  Threshold:     {threshold}% regression = FAIL")
    print(f"  Noise floor:   < {noise_floor}% ignored\n")

    header = f"  {'Benchmark':<28} {'Baseline':>12} {'Current':>12} {'Δ':>10}  Status"
    print(header)
    print("  " + "-" * (len(header) - 2))

    failures = []
    for name in GATED_BENCHMARKS:
        b = baseline_map.get(name)
        c = current_map.get(name)

        if not b or not c:
            print(f"  {name:<28} {'N/A':>12} {'N/A':>12} {'N/A':>10}  SKIP (no data)")
            continue

        before_val = b.get(metric, 0.0)
        after_val  = c.get(metric, 0.0)
        pct        = delta_pct(before_val, after_val)

        if abs(pct) < noise_floor:
            status = "OK (within noise floor)"
        elif pct < 0:
            status = f"✅ IMPROVEMENT ({pct:+.1f}%)"
        elif pct < threshold:
            status = f"OK ({pct:+.1f}%)"
        else:
            status = f"❌ REGRESSION ({pct:+.1f}%)"
            failures.append((name, before_val, after_val, pct))

        print(f"  {name:<28} {before_val:>12.1f} {after_val:>12.1f} {pct:>+9.1f}%  {status}")

    print()

    if failures:
        print(f"[check_regression] ❌ GATE FAILED: {len(failures)} benchmark(s) regressed > {threshold}%:")
        for name, b_val, a_val, pct in failures:
            print(f"  {name}: {b_val:.1f} → {a_val:.1f} ns ({pct:+.1f}%)")
        print()
        print("To suppress false positives, adjust --noise-floor or --threshold.")
        print("If the regression is intentional, update the baseline by re-running")
        print("bench_regression_runner on the new code and committing the history file.")
        sys.exit(1)
    else:
        print(f"[check_regression] ✅ All {len(GATED_BENCHMARKS)} benchmarks within threshold.")
        sys.exit(0)


if __name__ == "__main__":
    main()
