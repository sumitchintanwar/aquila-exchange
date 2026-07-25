#!/usr/bin/env python3
import argparse
import sys
import subprocess
import os

# --- Configuration ---
DIR = os.path.dirname(os.path.abspath(__file__))
WORKSPACE = os.path.abspath(os.path.join(DIR, ".."))
BIN_TARGET = os.path.join(WORKSPACE, "build", "performance", "bench_suite")

def check_os_linux():
    if sys.platform == 'win32':
        print("\033[91m[!] FATAL ERROR: This command requires Linux PMU/Kernel features.\033[0m")
        print("\033[93m[*] Please run this command inside WSL (Windows Subsystem for Linux) or a Linux container.\033[0m")
        sys.exit(1)

def run_benchmark(args):
    """Executes the Google Benchmark suite."""
    global BIN_TARGET
    if not os.path.exists(BIN_TARGET):
        if sys.platform == 'win32':
            # Check for windows build .exe extension
            BIN_TARGET += ".exe"
            
        if not os.path.exists(BIN_TARGET):
            print(f"[!] ERROR: Benchmark binary not found at {BIN_TARGET}")
            print("[!] Please compile the project using CMake first.")
            sys.exit(1)

    cmd = [BIN_TARGET]
    if args.filter:
        cmd.append(f"--benchmark_filter={args.filter}")
    if args.json:
        cmd.append("--benchmark_out_format=json")
        cmd.append(f"--benchmark_out={args.json}")
        
    print(f"[*] Executing Benchmark: {' '.join(cmd)}")
    subprocess.run(cmd)

def run_compare(args):
    """Executes the A/B Regression Math Engine."""
    script_path = os.path.join(DIR, "scripts", "compare_benchmarks.py")
    cmd = [sys.executable, script_path, args.baseline, args.target]
    if args.fail_on:
        cmd.extend(["--fail-on", str(args.fail_on)])
    print(f"[*] Comparing {args.baseline} against {args.target}...")
    result = subprocess.run(cmd)
    sys.exit(result.returncode)

def run_flamegraph(args):
    """Executes Brendan Gregg's FlameGraph pipeline."""
    check_os_linux()
    script_path = os.path.join(DIR, "scripts", "run_profiling.sh")
    print("[*] Initiating Deep Profiling Pipeline...")
    subprocess.run(["bash", script_path])

def run_export(args):
    """Generates the Interactive HTML Dashboard."""
    script_path = os.path.join(DIR, "scripts", "generate_dashboard.py")
    cmd = [sys.executable, script_path] + args.jsons
    if args.out:
        cmd.extend(["--out", args.out])
    print("[*] Compiling Interactive HTML Dashboard...")
    subprocess.run(cmd)

def run_summary(args):
    """Generates the Markdown Table summary."""
    script_path = os.path.join(DIR, "scripts", "report_generator.py")
    cmd = [sys.executable, script_path, args.json]
    if args.out:
        cmd.extend(["--md", args.out])
    print("[*] Generating Markdown Summary...")
    subprocess.run(cmd)

def run_perf(args):
    """Executes the C++ binary wrapped inside Linux perf stat."""
    check_os_linux()
    cmd = ["perf", "stat", "-d", BIN_TARGET]
    if args.filter:
        cmd.append(f"--benchmark_filter={args.filter}")
    print(f"[*] Executing Raw PMU Stat: {' '.join(cmd)}")
    subprocess.run(cmd)

def main():
    parser = argparse.ArgumentParser(
        prog="hft-perf",
        description="Tier-1 Market Makers HFT Performance Explorer - Unified CLI for Telemetry & Profiling"
    )
    
    subparsers = parser.add_subparsers(dest="command", help="Available commands")
    subparsers.required = True

    # 1. Benchmark
    parser_bench = subparsers.add_parser("benchmark", help="Execute the C++ benchmarking suite")
    parser_bench.add_argument("--filter", type=str, help="Regex filter for specific benchmarks (e.g. 'OrderBook')")
    parser_bench.add_argument("--json", type=str, default="results.json", help="Path to output the JSON telemetry payload")
    parser_bench.set_defaults(func=run_benchmark)

    # 2. Compare
    parser_comp = subparsers.add_parser("compare", help="Compare two historical JSON runs to detect algorithmic regressions")
    parser_comp.add_argument("baseline", help="Baseline JSON file (e.g., from main branch)")
    parser_comp.add_argument("target", help="Target JSON file (e.g., from current PR)")
    parser_comp.add_argument("--fail-on", type=float, default=2.0, help="Exit with code 1 if latency regression exceeds X%")
    parser_comp.set_defaults(func=run_compare)

    # 3. Flamegraph / Profile
    parser_flame = subparsers.add_parser("flamegraph", help="[Linux Only] Generate an interactive CPU Call-Graph SVG via perf record")
    parser_flame.set_defaults(func=run_flamegraph)
    
    # 4. Export (Dashboard)
    parser_exp = subparsers.add_parser("export", help="Compile historical JSON payloads into an interactive HTML dashboard")
    parser_exp.add_argument("jsons", nargs="+", help="One or more JSON result files to visualize")
    parser_exp.add_argument("--out", default="dashboard.html", help="Path to output the HTML dashboard")
    parser_exp.set_defaults(func=run_export)

    # 5. Summary
    parser_sum = subparsers.add_parser("summary", help="Generate a Github-flavored Markdown table from a JSON payload")
    parser_sum.add_argument("json", help="Input JSON result file")
    parser_sum.add_argument("--out", default="report.md", help="Path to output the Markdown file")
    parser_sum.set_defaults(func=run_summary)
    
    # 6. Perf Stat
    parser_perf = subparsers.add_parser("perf", help="[Linux Only] Run benchmark suite through native perf stat for raw PMU dump")
    parser_perf.add_argument("--filter", type=str, help="Regex filter for specific benchmarks")
    parser_perf.set_defaults(func=run_perf)

    # Note: 'histogram' and 'latency analysis' are inherently handled by 'export' HTML dashboard 
    # and Google Benchmark's native text console output.
    
    args = parser.parse_args()
    
    # Enable terminal colors on Windows if possible
    if sys.platform == 'win32':
        os.system('color')
        
    args.func(args)

if __name__ == "__main__":
    main()
