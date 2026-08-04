#!/usr/bin/env python3
"""
scripts/generate_report.py

Reads docs/metrics/regression_history.jsonl and generates:
  - A human-readable Markdown report with hardware context, tail stats tables,
    and performance-over-time comparisons.
  - Optionally a JSON summary for CI consumption.

Usage:
    python scripts/generate_report.py
    python scripts/generate_report.py --out docs/metrics/latest_report.md
    python scripts/generate_report.py --json docs/metrics/latest_summary.json
    python scripts/generate_report.py --last N  # compare last N runs

Exit codes:
    0 — success
    1 — no data found
"""

import json
import sys
import argparse
import os
from collections import defaultdict
from datetime import datetime

HISTORY_PATH = os.path.join(os.path.dirname(__file__), "..",
                             "docs", "metrics", "regression_history.jsonl")

BENCHMARKS_ORDERED = [
    "orderbook_insert",
    "orderbook_cancel",
    "orderbook_match",
    "risk_validation",
    "wal_append_async",
    "snapshot_save_50k",
]

PERCENTILE_COLS = ["p50_ns", "p99_ns", "p999_ns", "p9999_ns"]
LABEL = {"p50_ns": "p50", "p99_ns": "p99", "p999_ns": "p99.9", "p9999_ns": "p99.99"}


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


def fmt_ns(ns):
    """Format nanoseconds into a human-readable string."""
    if ns is None:
        return "N/A"
    if ns >= 1_000_000:
        return f"{ns/1_000_000:.3f} ms"
    elif ns >= 1_000:
        return f"{ns/1_000:.2f} µs"
    else:
        return f"{ns:.1f} ns"


def delta_pct(before, after):
    if before is None or before == 0:
        return None
    return (after - before) / before * 100.0


def fmt_delta(pct):
    if pct is None:
        return "N/A"
    sign = "+" if pct > 0 else ""
    return f"{sign}{pct:.1f}%"


def hw_section(record):
    hw_keys = [
        ("cpu_model",      "CPU Model"),
        ("microarch",      "Microarchitecture"),
        ("logical_cpus",   "Logical CPUs"),
        ("physical_cores", "Physical Cores"),
        ("smt",            "SMT"),
        ("base_freq_ghz",  "Base Frequency"),
        ("freq_governor",  "Freq Governor"),
        ("numa",           "NUMA Topology"),
        ("hugepages",      "Huge Pages"),
        ("kernel",         "Kernel"),
        ("os",             "OS"),
        ("compiler",       "Compiler"),
        ("compiler_flags", "Compiler Flags"),
        ("cpp_std",        "C++ Standard"),
    ]
    lines = ["## Hardware Context\n"]
    lines.append("| Property | Value |")
    lines.append("|---|---|")
    for key, label in hw_keys:
        val = record.get(key, "unknown")
        if key == "base_freq_ghz" and isinstance(val, float):
            val = f"{val:.3f} GHz"
        lines.append(f"| {label} | {str(val)[:80]} |")
    lines.append("")
    return "\n".join(lines)


def stats_table(records, title):
    """Generate a markdown table for a group of benchmark records."""
    lines = [f"### {title}\n"]
    lines.append(f"| Benchmark | N | p50 | p99 | p99.9 | p99.99 | mean | stddev |")
    lines.append("|---|---|---|---|---|---|---|---|")
    for r in records:
        name    = r.get("benchmark", "?")
        n       = r.get("n", 0)
        p50     = fmt_ns(r.get("p50_ns"))
        p99     = fmt_ns(r.get("p99_ns"))
        p999    = fmt_ns(r.get("p999_ns"))
        p9999   = fmt_ns(r.get("p9999_ns"))
        mean    = fmt_ns(r.get("mean_ns"))
        stddev  = fmt_ns(r.get("stddev_ns"))
        lines.append(f"| `{name}` | {n:,} | {p50} | {p99} | {p999} | {p9999} | {mean} | {stddev} |")
    lines.append("")
    return "\n".join(lines)


def diff_table(before_map, after_map, commit_before, commit_after):
    lines = [f"## Performance Delta: `{commit_before}` → `{commit_after}`\n"]
    lines.append("> ✅ = improvement (lower latency)  ⚠️ = regression  — = no change\n")
    lines.append("| Benchmark | p50 Δ | p99 Δ | p99.9 Δ | p99.99 Δ |")
    lines.append("|---|---|---|---|---|")

    for name in BENCHMARKS_ORDERED:
        b = before_map.get(name)
        a = after_map.get(name)
        if not b or not a:
            continue
        cells = []
        for col in PERCENTILE_COLS:
            pct = delta_pct(b.get(col), a.get(col))
            if pct is None:
                cells.append("N/A")
            elif abs(pct) < 2.0:
                cells.append(f"— ({fmt_delta(pct)})")
            elif pct < 0:
                cells.append(f"✅ {fmt_delta(pct)}")
            else:
                cells.append(f"⚠️ {fmt_delta(pct)}")
        lines.append(f"| `{name}` | " + " | ".join(cells) + " |")
    lines.append("")
    return "\n".join(lines)


def generate_markdown(records, last_n=2):
    md = []
    md.append("# Aquila Exchange — Benchmark Report\n")
    md.append(f"_Generated: {datetime.utcnow().strftime('%Y-%m-%dT%H:%M:%SZ')}_\n")
    md.append("> All metrics are **measured values** on the recorded hardware platform.  ")
    md.append("> No projected or estimated figures are included.\n")

    if not records:
        md.append("_No benchmark records found in regression_history.jsonl._\n")
        return "\n".join(md)

    # Group by commit
    by_commit = defaultdict(list)
    for r in records:
        by_commit[r.get("commit", "unknown")].append(r)

    commits = list(by_commit.keys())

    # Hardware context from latest record
    latest_record = records[-1]
    md.append(hw_section(latest_record))

    # Latest results table
    latest_commit = commits[-1]
    latest = by_commit[latest_commit]
    md.append(f"## Latest Results — commit `{latest_commit}`\n")
    md.append(stats_table(latest, "Regression-Critical Benchmarks"))

    # Reproducibility section
    md.append("## Reproducibility\n")
    md.append("All published benchmark results can be reproduced using:\n")
    md.append("```bash")
    md.append("cmake -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++")
    md.append("cmake --build build -j$(nproc)")
    md.append("./build/bench_regression_runner")
    md.append("python scripts/generate_report.py --out docs/metrics/latest_report.md")
    md.append("```\n")
    md.append("> [!IMPORTANT]")
    md.append("> For fully reproducible nanosecond-scale numbers, run on dedicated bare-metal hardware")
    md.append("> with SMT disabled, the CPU governor set to `performance`, and all background services")
    md.append("> terminated. See `docs/metrics/benchmark_methodology.md` for complete instructions.\n")

    # Delta table (last two commits)
    if len(commits) >= 2:
        prev_commit = commits[-2]
        before_map  = {r["benchmark"]: r for r in by_commit[prev_commit]}
        after_map   = {r["benchmark"]: r for r in by_commit[latest_commit]}
        md.append(diff_table(before_map, after_map, prev_commit, latest_commit))

    # Commit history table
    md.append("## Commit History\n")
    md.append("| Commit | Timestamp | Benchmarks |")
    md.append("|---|---|---|")
    for c in reversed(commits[-10:]):   # last 10
        sample = by_commit[c][0]
        ts   = sample.get("ts", "?")
        count = len(by_commit[c])
        md.append(f"| `{c}` | {ts} | {count} benchmark(s) |")
    md.append("")

    return "\n".join(md)


def main():
    parser = argparse.ArgumentParser(description="Generate benchmark report from regression history")
    parser.add_argument("--history", default=HISTORY_PATH, help="Path to regression_history.jsonl")
    parser.add_argument("--out", default=None, help="Write Markdown report to this path")
    parser.add_argument("--json", default=None, help="Write JSON summary to this path")
    parser.add_argument("--last", type=int, default=2, help="Number of commits to diff")
    args = parser.parse_args()

    records = load_history(args.history)

    if not records:
        print(f"[generate_report] No records found in {args.history}", file=sys.stderr)
        sys.exit(1)

    print(f"[generate_report] Loaded {len(records)} records from {args.history}")

    md = generate_markdown(records, last_n=args.last)

    if args.out:
        os.makedirs(os.path.dirname(args.out), exist_ok=True)
        with open(args.out, "w") as f:
            f.write(md)
        print(f"[generate_report] Report written to {args.out}")
    else:
        print(md)

    if args.json:
        by_commit = defaultdict(list)
        for r in records:
            by_commit[r.get("commit", "unknown")].append(r)
        commits = list(by_commit.keys())
        summary = {
            "generated_at":   datetime.utcnow().isoformat() + "Z",
            "total_records":  len(records),
            "commits":        commits,
            "latest_commit":  commits[-1] if commits else None,
            "latest_results": by_commit[commits[-1]] if commits else [],
        }
        os.makedirs(os.path.dirname(args.json), exist_ok=True)
        with open(args.json, "w") as f:
            json.dump(summary, f, indent=2)
        print(f"[generate_report] JSON summary written to {args.json}")

    sys.exit(0)


if __name__ == "__main__":
    main()
