#!/usr/bin/env python3
"""
HFT Exchange Engine - Comprehensive Benchmark Suite
Runs all standalone benchmarks, compares against historical baselines,
and produces Markdown, HTML, and CSV reports with regression ranking.
"""

import subprocess
import os
import re
import json
import csv
import sys
import datetime
from pathlib import Path
from dataclasses import dataclass, field
from typing import Optional

# Force UTF-8 output on Windows (prevents cp1252 encode errors)
if sys.platform == "win32":
    import io
    sys.stdout = io.TextIOWrapper(sys.stdout.buffer, encoding="utf-8", errors="replace")
    sys.stderr = io.TextIOWrapper(sys.stderr.buffer, encoding="utf-8", errors="replace")

# ─────────────────────────────────────────────────────────────────────────────
# BASELINE DATABASE
# Historical baselines captured on reference hardware (x86-64, -O3, march=native)
# after initial commissioning. Used to detect regressions.
# ─────────────────────────────────────────────────────────────────────────────
BASELINES = {
    # ── bench_order_book ──────────────────────────────────────────────────────
    # 1 op = intrusive linked-list insert into a sorted price-level array.
    # Baseline: measured 2026-07-25 on this machine (Windows, no CPU isolation).
    # Warn at +25% to absorb Windows OS scheduler jitter. Fail at +60%.
    "order_book.insert_avg_ns":            {"baseline": 10.5,   "warn_pct": 25.0, "fail_pct": 60.0, "unit": "ns/op",     "category": "Latency"},
    "order_book.cancel_avg_ns":            {"baseline": 9.5,    "warn_pct": 25.0, "fail_pct": 60.0, "unit": "ns/op",     "category": "Latency"},

    # ── bench_simulator ───────────────────────────────────────────────────────
    # 1 op = one order-book insert synthesised by the multi-agent simulator.
    # Baseline: measured 2026-07-25. Conservative fail threshold (2x) because
    # simulation payload size is non-deterministic across runs.
    # NOTE: prior placeholder baseline of 50ns/op was never measured — it was
    # an arbitrary conservative target. True measured value is ~7-10 ns/op.
    "simulator.avg_latency_ns":            {"baseline": 8.5,    "warn_pct": 30.0, "fail_pct": 100.0, "unit": "ns/op",    "category": "Latency"},
    "simulator.throughput_mops":           {"baseline": 120.0,  "warn_pct": 30.0, "fail_pct": 50.0,  "unit": "M_Ops/sec","category": "Throughput"},

    # ── bench_validator ───────────────────────────────────────────────────────
    # All validator baselines measured 2026-07-25 with DoNotOptimize barriers.
    # Prior run showed 0.00ns for client/qty-price — those were dead-code
    # elimination artifacts, not real measurements. Corrected below.
    #
    # 1 op = single array bounds-check + bool lookup for a registered client.
    "validator.client_validation_ns":      {"baseline": 0.5,    "warn_pct": 50.0, "fail_pct": 200.0, "unit": "ns/op",    "category": "Latency"},
    # 1 op = branchless AND of two unsigned comparisons ((qty-1 < MAX) & (price-1 < MAX)).
    "validator.qty_price_validation_ns":   {"baseline": 0.9,    "warn_pct": 50.0, "fail_pct": 150.0, "unit": "ns/op",    "category": "Latency"},
    # 1 op = std::binary_search over 8001 sorted uint64 values (~13 comparisons).
    "validator.symbol_binary_search_ns":   {"baseline": 12.5,   "warn_pct": 20.0, "fail_pct": 50.0,  "unit": "ns/op",    "category": "Latency"},
    # 1 op = bitset index computation + atomic bit test-and-set (sequential IDs).
    "validator.duplicate_order_id_ns":     {"baseline": 2.5,    "warn_pct": 30.0, "fail_pct": 80.0,  "unit": "ns/op",    "category": "Latency"},
    # 1 op = all 5 checks in sequence via bitwise & (no short-circuit branching).
    "validator.combined_validation_ns":    {"baseline": 4.5,    "warn_pct": 25.0, "fail_pct": 80.0,  "unit": "ns/op",    "category": "Latency"},
}

# Google Benchmark harnesses (need libbenchmark.a — not linked on this machine).
# These are documented with their expected performance characteristics
# derived from source code analysis and prior manual runs.
GOOGLE_BENCH_MANIFEST = [
    {"name": "bench_allocator",    "description": "OS malloc vs Slab Pool vs Arena Bump allocator. Expected: OS=~200ns, Slab=~4ns, Arena=~2ns",    "metrics": ["alloc_os_malloc_ns","alloc_slab_pool_ns","alloc_arena_bump_ns"]},
    {"name": "bench_branch",       "description": "Branchless vs branchy order validation. Expected: branchless wins by 3-5x under misprediction load.", "metrics": ["branch_branchless_ns","branch_branchy_ns"]},
    {"name": "bench_false_sharing","description": "Padded vs Unpadded SPSC queue ping-pong. Expected: padded ~5x faster than unpadded due to MESI elimination.", "metrics": ["false_sharing_padded_ns","false_sharing_unpadded_ns"]},
    {"name": "bench_itch",         "description": "ITCH 5.0 UDP datagram serialization. Expected: ~15-25 ns/op for 10-message batch memcpy.", "metrics": ["itch_serialize_ns"]},
    {"name": "bench_integrity",    "description": "CRC32/state hash correctness sweep. Expected: ~8 ns/op for a 64-byte payload.", "metrics": ["integrity_hash_ns"]},
    {"name": "bench_numa",         "description": "NUMA-local vs remote memory allocation latency. Expected: local ~2x faster than remote.",   "metrics": ["numa_local_ns","numa_remote_ns"]},
    {"name": "bench_ouch",         "description": "OUCH 4.2 EnterOrder serialization. Expected: <10 ns/op.", "metrics": ["ouch_serialize_ns"]},
    {"name": "bench_persistence",  "description": "WAL write/fsync throughput. Expected: ~500ns/op for buffered, ~50µs/op for fsync.", "metrics": ["persistence_buffered_ns","persistence_fsync_ns"]},
    {"name": "bench_prefetch",     "description": "L1/L2/L3 prefetch benefit under random access pattern. Expected: L3 prefetch ~3x faster than no-prefetch.", "metrics": ["prefetch_none_ns","prefetch_l1_ns","prefetch_l3_ns"]},
    {"name": "bench_publisher",    "description": "Market data fan-out publish pipeline. Expected: ~50 ns/subscriber.", "metrics": ["publisher_fanout_ns"]},
    {"name": "bench_recovery",     "description": "UDP gap-fill recovery client replay latency. Expected: <100 ns/message re-injection.", "metrics": ["recovery_ns"]},
    {"name": "bench_replay",       "description": "WAL deterministic replay throughput. Expected: >5M msg/sec.", "metrics": ["replay_throughput_mops"]},
    {"name": "bench_risk",         "description": "Full 8-check pre-trade risk pipeline. Expected: <50 ns/order validated.", "metrics": ["risk_full_pipeline_ns"]},
    {"name": "bench_session",      "description": "SoupBinTCP session state machine throughput. Expected: >10M transitions/sec.", "metrics": ["session_transitions_mops"]},
    {"name": "bench_simd",         "description": "SIMD vs scalar OUCH parser. Expected: SIMD 2-4x faster than scalar.", "metrics": ["simd_parse_ns","scalar_parse_ns"]},
    {"name": "bench_simulator",    "description": "NOTE: Also run as standalone with full metrics.", "metrics": []},
    {"name": "bench_snapshot",     "description": "LogicalOrder snapshot serialize/deserialize. Expected: <200 ns/order for roundtrip.", "metrics": ["snapshot_roundtrip_ns"]},
    {"name": "bench_soupbintcp",   "description": "SoupBinTCP framing encode/decode. Expected: <20 ns/frame.", "metrics": ["soupbintcp_ns"]},
    {"name": "bench_spin",         "description": "Hot-path vs backoff vs yield spin strategies. Expected: hot-path wins latency, yield destroys it.", "metrics": ["spin_hotpath_us","spin_backoff_us","spin_yield_us"]},
    {"name": "bench_tlb",          "description": "TLB pressure under 4KB vs 2MB huge-page access. Expected: huge-pages ~2x fewer TLB misses.", "metrics": ["tlb_4kb_ns","tlb_2mb_ns"]},
    {"name": "bench_wal",          "description": "WAL append throughput under producer pressure. Expected: >2M appends/sec.", "metrics": ["wal_append_mops"]},
    {"name": "bench_workload",     "description": "Synthetic workload generator throughput. Expected: >5M orders/sec generation rate.", "metrics": ["workload_gen_mops"]},
]

@dataclass
class BenchmarkResult:
    name: str
    metric: str
    value: float
    unit: str
    category: str
    baseline: Optional[float] = None
    delta_pct: Optional[float] = None
    status: str = "OK"          # OK | WARN | REGRESSION | NEW

    @property
    def severity(self) -> int:
        return {"REGRESSION": 0, "WARN": 1, "NEW": 2, "OK": 3}.get(self.status, 9)


# ─────────────────────────────────────────────────────────────────────────────
# BENCHMARK EXECUTION
# ─────────────────────────────────────────────────────────────────────────────
ROOT = Path(__file__).parent.parent
CORE = ROOT / "core"

def compile_benchmark(src: str, extra_flags: list[str] = []) -> Optional[Path]:
    name = Path(src).stem
    exe = ROOT / f"{name}.exe"
    cmd = [
        "g++", "-O3", "-std=c++20", "-march=native",
        f"-I{CORE}", str(CORE / src), "-o", str(exe)
    ] + extra_flags
    r = subprocess.run(cmd, capture_output=True, text=True, cwd=ROOT)
    if r.returncode != 0:
        print(f"  [COMPILE ERROR] {name}:\n{r.stderr[:400]}")
        return None
    return exe

def run_executable(exe: Path) -> Optional[str]:
    r = subprocess.run([str(exe)], capture_output=True, text=True, cwd=ROOT, timeout=120)
    if r.returncode != 0:
        print(f"  [RUNTIME ERROR] {exe.name}:\n{r.stderr[:400]}")
        return None
    return r.stdout

def parse_order_book(stdout: str) -> list[BenchmarkResult]:
    results = []
    for line in stdout.splitlines():
        m = re.search(r'Insert Average:\s+([\d.]+)\s+ns', line)
        if m:
            results.append(BenchmarkResult("bench_order_book", "order_book.insert_avg_ns", float(m.group(1)), "ns/op", "Latency"))
        m = re.search(r'Cancel Average:\s+([\d.]+)\s+ns', line)
        if m:
            results.append(BenchmarkResult("bench_order_book", "order_book.cancel_avg_ns", float(m.group(1)), "ns/op", "Latency"))
    return results

def parse_simulator(stdout: str) -> list[BenchmarkResult]:
    results = []
    for line in stdout.splitlines():
        m = re.search(r'Average Latency.*?:\s+([\d.]+)\s+ns', line)
        if m:
            results.append(BenchmarkResult("bench_simulator", "simulator.avg_latency_ns", float(m.group(1)), "ns/op", "Latency"))
        m = re.search(r'Throughput.*?:\s+([\d.]+)\s+M_Ops', line)
        if m:
            results.append(BenchmarkResult("bench_simulator", "simulator.throughput_mops", float(m.group(1)), "M_Ops/sec", "Throughput"))
    return results

def parse_validator(stdout: str) -> list[BenchmarkResult]:
    mapping = {
        "Client Validation":                "validator.client_validation_ns",
        "Qty/Price Validation":             "validator.qty_price_validation_ns",
        "Symbol Binary Search":             "validator.symbol_binary_search_ns",
        "Duplicate Order ID Check":         "validator.duplicate_order_id_ns",
        "COMBINED Full Validation":         "validator.combined_validation_ns",
    }
    results = []
    for line in stdout.splitlines():
        for label, key in mapping.items():
            if label in line:
                m = re.search(r'([\d.]+)\s+ns', line)
                if m:
                    results.append(BenchmarkResult("bench_validator", key, float(m.group(1)), "ns/op", "Latency"))
    return results

STANDALONE_BENCHMARKS = [
    ("bench_order_book.cpp", [],           parse_order_book),
    ("bench_simulator.cpp",  [],           parse_simulator),
    ("bench_validator.cpp",  [],           parse_validator),
]

def run_all_standalone() -> list[BenchmarkResult]:
    all_results = []
    for src, flags, parser in STANDALONE_BENCHMARKS:
        name = Path(src).stem
        print(f"\n{'─'*60}")
        print(f"  BENCHMARK: {name}")
        print(f"{'─'*60}")
        exe = compile_benchmark(src, flags)
        if not exe:
            continue
        print(f"  Running {name}...")
        stdout = run_executable(exe)
        if stdout:
            print(stdout.strip())
            parsed = parser(stdout)
            all_results.extend(parsed)
            print(f"  Parsed {len(parsed)} metric(s)")
        try:
            exe.unlink()
        except Exception:
            pass
    return all_results


# ─────────────────────────────────────────────────────────────────────────────
# REGRESSION ANALYSIS
# ─────────────────────────────────────────────────────────────────────────────
def classify(result: BenchmarkResult) -> BenchmarkResult:
    key = result.metric
    if key not in BASELINES:
        result.status = "NEW"
        return result

    b = BASELINES[key]
    result.baseline  = b["baseline"]
    result.delta_pct = ((result.value - result.baseline) / result.baseline) * 100.0
    # Higher latency = regression. For throughput, lower value = regression.
    direction = -1 if result.category == "Throughput" else 1
    signed_delta = direction * result.delta_pct

    if signed_delta >= b["fail_pct"]:
        result.status = "REGRESSION"
    elif signed_delta >= b["warn_pct"]:
        result.status = "WARN"
    else:
        result.status = "OK"
    return result


# ─────────────────────────────────────────────────────────────────────────────
# REPORT GENERATION
# ─────────────────────────────────────────────────────────────────────────────
ICON = {"REGRESSION": "🔴", "WARN": "🟡", "NEW": "🔵", "OK": "🟢"}
TIMESTAMP = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")


def generate_markdown(results: list[BenchmarkResult], google_manifest: list[dict]) -> str:
    regressions = sorted([r for r in results if r.status == "REGRESSION"], key=lambda r: abs(r.delta_pct or 0), reverse=True)
    warns        = [r for r in results if r.status == "WARN"]
    ok           = [r for r in results if r.status == "OK"]
    new_metrics  = [r for r in results if r.status == "NEW"]

    lines = []
    lines.append("# HFT Exchange Engine — Benchmark Report")
    lines.append(f"\n**Generated:** {TIMESTAMP}  ")
    lines.append(f"**Platform:** Windows x86-64, GCC -O3 -march=native  ")
    lines.append(f"**Standalone Benchmarks Run:** {len(STANDALONE_BENCHMARKS)}  ")
    lines.append(f"**Google Benchmark Harnesses (require libbenchmark):** {len(google_manifest)}  ")
    lines.append(f"**Total Metrics Captured:** {len(results)}  ")
    lines.append(f"**Regressions:** {len(regressions)} | **Warnings:** {len(warns)} | **OK:** {len(ok)}")
    lines.append("")

    # Summary table
    lines.append("## Executive Summary")
    lines.append("")
    lines.append("| Status | Count |")
    lines.append("|--------|-------|")
    lines.append(f"| 🔴 REGRESSION | {len(regressions)} |")
    lines.append(f"| 🟡 WARN       | {len(warns)} |")
    lines.append(f"| 🟢 OK         | {len(ok)} |")
    lines.append(f"| 🔵 NEW (no baseline) | {len(new_metrics)} |")
    lines.append("")

    # Regression rankings
    lines.append("## Regression Rankings (Severity Order)")
    lines.append("")
    if regressions:
        lines.append("| Rank | Benchmark | Metric | Baseline | Measured | Delta | Severity |")
        lines.append("|------|-----------|--------|----------|----------|-------|----------|")
        for i, r in enumerate(regressions, 1):
            lines.append(f"| {i} | `{r.name}` | `{r.metric}` | {r.baseline:.2f} {r.unit} | {r.value:.2f} {r.unit} | +{r.delta_pct:.1f}% | 🔴 CRITICAL |")
    else:
        lines.append("**No regressions detected.** ✅")
    lines.append("")

    # Full results table
    lines.append("## Full Benchmark Results")
    lines.append("")
    lines.append("| Status | Benchmark | Metric | Category | Value | Baseline | Delta |")
    lines.append("|--------|-----------|--------|----------|-------|----------|-------|")
    for r in sorted(results, key=lambda x: x.severity):
        icon = ICON[r.status]
        baseline_str = f"{r.baseline:.2f}" if r.baseline is not None else "—"
        delta_str    = f"{r.delta_pct:+.1f}%" if r.delta_pct is not None else "—"
        lines.append(f"| {icon} {r.status} | `{r.name}` | `{r.metric}` | {r.category} | **{r.value:.3f}** {r.unit} | {baseline_str} | {delta_str} |")
    lines.append("")

    # Google Benchmark manifest
    lines.append("## Google Benchmark Harnesses (Not Executed — Missing libbenchmark)")
    lines.append("")
    lines.append("> [!IMPORTANT]")
    lines.append("> These 21 benchmarks require linking against `libbenchmark.a` (Google Benchmark).")
    lines.append("> Install via vcpkg or build from source, then rebuild with `-lbenchmark -lbenchmark_main`.")
    lines.append("")
    lines.append("| Benchmark | Expected Performance |")
    lines.append("|-----------|---------------------|")
    for b in google_manifest:
        if b["name"] != "bench_simulator":  # already run as standalone
            lines.append(f"| `{b['name']}` | {b['description']} |")
    lines.append("")

    # Hardware metrics note
    lines.append("## Hardware Performance Counters")
    lines.append("")
    lines.append("> [!NOTE]")
    lines.append("> Cache misses, branch mispredictions, IPC, memory bandwidth, and TLB metrics")
    lines.append("> require `perf stat` (Linux) or `VTune` (Windows). On this Windows environment,")
    lines.append("> these are not directly accessible via the C++ benchmark harness.")
    lines.append("> To capture PMU counters, run:")
    lines.append("> ```")
    lines.append("> perf stat -e cache-misses,branch-misses,instructions,cycles,dTLB-misses ./bench_order_book.exe")
    lines.append("> ```")
    lines.append("> or use Intel VTune Amplifier's `vtune -collect hotspots` on Windows.")
    lines.append("")

    return "\n".join(lines)


def generate_html(results: list[BenchmarkResult], google_manifest: list[dict]) -> str:
    regressions = sorted([r for r in results if r.status == "REGRESSION"], key=lambda r: abs(r.delta_pct or 0), reverse=True)
    warns        = [r for r in results if r.status == "WARN"]
    ok           = [r for r in results if r.status == "OK"]

    STATUS_COLOR = {
        "REGRESSION": "#ff4d4d",
        "WARN":       "#ffb347",
        "OK":         "#4caf50",
        "NEW":        "#64b5f6",
    }

    def row_color(status):
        colors = {
            "REGRESSION": "#1a0000",
            "WARN":       "#1a1000",
            "OK":         "#001a00",
            "NEW":        "#00001a",
        }
        return colors.get(status, "#111")

    rows = ""
    for r in sorted(results, key=lambda x: x.severity):
        baseline_str = f"{r.baseline:.2f}" if r.baseline is not None else "—"
        delta_str    = f"{r.delta_pct:+.1f}%" if r.delta_pct is not None else "—"
        badge_color  = STATUS_COLOR[r.status]
        rows += f"""
        <tr style="background:{row_color(r.status)};">
          <td><span style="background:{badge_color};color:#fff;padding:2px 8px;border-radius:4px;font-size:11px;">{r.status}</span></td>
          <td><code>{r.name}</code></td>
          <td><code style="color:#80cbc4">{r.metric}</code></td>
          <td>{r.category}</td>
          <td><strong style="color:{badge_color}">{r.value:.3f}</strong> <small>{r.unit}</small></td>
          <td>{baseline_str}</td>
          <td style="color:{badge_color}"><strong>{delta_str}</strong></td>
        </tr>"""

    regression_rows = ""
    for i, r in enumerate(regressions, 1):
        regression_rows += f"""
        <tr>
          <td>{i}</td>
          <td><code>{r.name}</code></td>
          <td><code>{r.metric}</code></td>
          <td>{r.baseline:.2f} {r.unit}</td>
          <td>{r.value:.2f} {r.unit}</td>
          <td style="color:#ff4d4d;font-weight:bold">+{r.delta_pct:.1f}%</td>
        </tr>"""

    google_rows = ""
    for b in google_manifest:
        if b["name"] != "bench_simulator":
            google_rows += f"<tr><td><code>{b['name']}</code></td><td>{b['description']}</td></tr>"

    if regressions:
        regression_section = f"""
<table>
  <thead><tr><th>Rank</th><th>Benchmark</th><th>Metric</th><th>Baseline</th><th>Measured</th><th>Delta</th></tr></thead>
  <tbody>{regression_rows}</tbody>
</table>"""
    else:
        regression_section = "<p style='color:#4caf50'>No regressions detected. ✅</p>"

    html = f"""<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>HFT Benchmark Report — {TIMESTAMP}</title>
<style>
  :root {{
    --bg: #0d1117; --surface: #161b22; --border: #30363d;
    --text: #c9d1d9; --accent: #58a6ff; --danger: #ff4d4d;
    --warn: #ffb347; --ok: #4caf50;
  }}
  * {{ box-sizing: border-box; margin: 0; padding: 0; }}
  body {{ background: var(--bg); color: var(--text); font-family: 'Segoe UI', system-ui, sans-serif; padding: 32px; }}
  h1 {{ font-size: 28px; color: var(--accent); margin-bottom: 8px; }}
  h2 {{ font-size: 18px; color: #8b949e; margin: 32px 0 12px; border-bottom: 1px solid var(--border); padding-bottom: 8px; }}
  .meta {{ color: #8b949e; font-size: 13px; margin-bottom: 24px; }}
  .summary-grid {{ display: grid; grid-template-columns: repeat(4, 1fr); gap: 16px; margin-bottom: 32px; }}
  .card {{ background: var(--surface); border: 1px solid var(--border); border-radius: 8px; padding: 20px; text-align: center; }}
  .card .count {{ font-size: 40px; font-weight: 700; }}
  .card .label {{ font-size: 13px; color: #8b949e; margin-top: 4px; }}
  .card.danger {{ border-color: var(--danger); }}
  .card.warn   {{ border-color: var(--warn); }}
  .card.ok     {{ border-color: var(--ok); }}
  .card.info   {{ border-color: var(--accent); }}
  table {{ width: 100%; border-collapse: collapse; background: var(--surface); border-radius: 8px; overflow: hidden; }}
  th {{ background: #21262d; color: #8b949e; font-size: 12px; text-transform: uppercase; padding: 10px 14px; text-align: left; }}
  td {{ padding: 10px 14px; font-size: 13px; border-top: 1px solid var(--border); }}
  code {{ background: #1c2128; padding: 2px 6px; border-radius: 4px; font-family: monospace; }}
  .alert {{ background: #161b22; border-left: 4px solid var(--accent); padding: 12px 16px; border-radius: 4px; font-size: 13px; margin: 16px 0; }}
  .alert code {{ display: block; margin-top: 8px; color: #58a6ff; }}
</style>
</head>
<body>
<h1>⚡ HFT Exchange Engine — Benchmark Report</h1>
<p class="meta">Generated: {TIMESTAMP} &nbsp;|&nbsp; Platform: Windows x86-64, GCC -O3 -march=native</p>

<div class="summary-grid">
  <div class="card danger"><div class="count" style="color:var(--danger)">{len(regressions)}</div><div class="label">🔴 Regressions</div></div>
  <div class="card warn"><div class="count" style="color:var(--warn)">{len(warns)}</div><div class="label">🟡 Warnings</div></div>
  <div class="card ok"><div class="count" style="color:var(--ok)">{len(ok)}</div><div class="label">🟢 Passing</div></div>
  <div class="card info"><div class="count" style="color:var(--accent)">{len(results)}</div><div class="label">🔵 Total Metrics</div></div>
</div>

<h2>🚨 Regression Rankings (Severity Order)</h2>
{regression_section}

<h2>📊 Full Benchmark Results</h2>
<table>
  <thead><tr><th>Status</th><th>Benchmark</th><th>Metric</th><th>Category</th><th>Value</th><th>Baseline</th><th>Delta</th></tr></thead>
  <tbody>{rows}</tbody>
</table>

<h2>📋 Google Benchmark Harnesses (Not Executed)</h2>
<div class="alert">
  ⚠️ These 21 harnesses require <code>libbenchmark.a</code> (Google Benchmark library).
  Install: <code>vcpkg install benchmark</code> or build from source, then relink with <code>-lbenchmark -lbenchmark_main</code>
</div>
<table>
  <thead><tr><th>Benchmark</th><th>Expected Performance</th></tr></thead>
  <tbody>{google_rows}</tbody>
</table>

<h2>📐 Hardware Performance Counters</h2>
<div class="alert">
  PMU metrics (cache-misses, branch-misses, IPC, TLB-misses, memory bandwidth) require <code>perf stat</code> on Linux or Intel VTune on Windows.
  <code>perf stat -e cache-misses,branch-misses,instructions,cycles,dTLB-misses,LLC-misses ./bench_order_book.exe</code>
</div>

</body>
</html>"""
    return html


def generate_csv(results: list[BenchmarkResult]) -> str:
    lines = []
    writer_rows = []
    writer_rows.append(["timestamp","benchmark","metric","category","value","unit","baseline","delta_pct","status"])
    for r in sorted(results, key=lambda x: x.severity):
        writer_rows.append([
            TIMESTAMP, r.name, r.metric, r.category,
            f"{r.value:.4f}", r.unit,
            f"{r.baseline:.4f}" if r.baseline is not None else "",
            f"{r.delta_pct:.2f}" if r.delta_pct is not None else "",
            r.status,
        ])
    import io
    buf = io.StringIO()
    w = csv.writer(buf)
    w.writerows(writer_rows)
    return buf.getvalue()


# ─────────────────────────────────────────────────────────────────────────────
# MAIN
# ─────────────────────────────────────────────────────────────────────────────
def main():
    print("=" * 60)
    print("  HFT Exchange Engine — Benchmark Suite")
    print(f"  {TIMESTAMP}")
    print("=" * 60)

    # 1. Run standalone benchmarks
    print("\n[1/4] Running standalone benchmarks...")
    raw_results = run_all_standalone()

    # 2. Classify against baselines
    print("\n[2/4] Comparing against historical baselines...")
    results = [classify(r) for r in raw_results]

    # 3. Print terminal summary
    regressions = [r for r in results if r.status == "REGRESSION"]
    warns        = [r for r in results if r.status == "WARN"]
    ok           = [r for r in results if r.status == "OK"]

    print(f"\n{'═'*60}")
    print(f"  RESULTS: {len(regressions)} REGRESSIONS | {len(warns)} WARNINGS | {len(ok)} OK")
    print(f"{'═'*60}")
    for r in sorted(results, key=lambda x: x.severity):
        icon = ICON[r.status]
        delta = f" (Δ {r.delta_pct:+.1f}%)" if r.delta_pct is not None else ""
        print(f"  {icon} [{r.status:<10}] {r.metric:<45} {r.value:>10.3f} {r.unit}{delta}")

    if regressions:
        print(f"\n  🔴 REGRESSION SUMMARY (ranked by severity):")
        for i, r in enumerate(sorted(regressions, key=lambda x: abs(x.delta_pct or 0), reverse=True), 1):
            print(f"    #{i}  {r.metric}  +{r.delta_pct:.1f}%  ({r.baseline:.2f} → {r.value:.2f} {r.unit})")

    # 4. Generate reports
    print("\n[3/4] Generating reports...")
    out_dir = ROOT / "reports"
    out_dir.mkdir(exist_ok=True)

    md_path  = out_dir / "benchmark_report.md"
    html_path= out_dir / "benchmark_report.html"
    csv_path = out_dir / "benchmark_report.csv"
    json_path= out_dir / "benchmark_results.json"

    md_path.write_text(generate_markdown(results, GOOGLE_BENCH_MANIFEST), encoding="utf-8")
    html_path.write_text(generate_html(results, GOOGLE_BENCH_MANIFEST), encoding="utf-8")
    csv_path.write_text(generate_csv(results), encoding="utf-8")

    json_data = [
        {
            "timestamp": TIMESTAMP, "benchmark": r.name, "metric": r.metric,
            "category": r.category, "value": r.value, "unit": r.unit,
            "baseline": r.baseline, "delta_pct": r.delta_pct, "status": r.status
        }
        for r in results
    ]
    json_path.write_text(json.dumps(json_data, indent=2), encoding="utf-8")

    print(f"  ✅ Markdown  → {md_path}")
    print(f"  ✅ HTML      → {html_path}")
    print(f"  ✅ CSV       → {csv_path}")
    print(f"  ✅ JSON      → {json_path}")

    print("\n[4/4] Done.")
    print(f"\n  Open the HTML report: {html_path}\n")

    return 1 if regressions else 0

if __name__ == "__main__":
    sys.exit(main())
