#!/usr/bin/env python3
import os
import sys
import subprocess
import time
import json
import csv
import re
import shutil
from datetime import datetime

ROOT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
METRICS_DIR = os.path.join(ROOT_DIR, "docs", "metrics")
LINUX_DIR = os.path.join(METRICS_DIR, "linux")
LINUX_RAW_DIR = os.path.join(LINUX_DIR, "raw")
LATEST_DIR = os.path.join(METRICS_DIR, "latest")
ARCHIVE_BASE = os.path.join(METRICS_DIR, "archive")
REGRESSION_HISTORY_PATH = os.path.join(METRICS_DIR, "regression_history.jsonl")

def run_cmd(cmd_list, capture=True, timeout=None):
    """Executes a command natively on Linux."""
    if capture:
        return subprocess.run(cmd_list, cwd=ROOT_DIR, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=timeout)
    else:
        return subprocess.run(cmd_list, cwd=ROOT_DIR, timeout=timeout)

def collect_hardware_metadata():
    """Collect hardware metadata on bare-metal Linux."""
    print("=== Collecting Hardware Metadata ===")
    meta = {}
    
    try:
        meta["os"] = run_cmd(["lsb_release", "-ds"]).stdout.strip()
        meta["kernel"] = run_cmd(["uname", "-r"]).stdout.strip()
        meta["cpu_model"] = run_cmd(["sh", "-c", "grep 'model name' /proc/cpuinfo | head -1 | cut -d':' -f2"]).stdout.strip()
        meta["logical_cpus"] = int(run_cmd(["nproc"]).stdout.strip())
        meta["physical_cores"] = run_cmd(["sh", "-c", "grep 'cpu cores' /proc/cpuinfo | head -1 | cut -d':' -f2"]).stdout.strip()
        meta["smt"] = run_cmd(["sh", "-c", "cat /sys/devices/system/cpu/smt/active 2>/dev/null || echo 'Unknown'"]).stdout.strip()
        meta["base_freq_ghz"] = run_cmd(["sh", "-c", "grep 'cpu MHz' /proc/cpuinfo | head -1 | cut -d':' -f2"]).stdout.strip()
        meta["freq_governor"] = run_cmd(["sh", "-c", "cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo 'Unknown'"]).stdout.strip()
        meta["numa"] = run_cmd(["sh", "-c", "numactl --hardware 2>/dev/null | grep available || echo 'Unknown'"]).stdout.strip()
        meta["hugepages"] = run_cmd(["sh", "-c", "grep HugePages_Total /proc/meminfo | awk '{print $2}'"]).stdout.strip()
        compiler_out = run_cmd(["clang++", "--version"]).stdout.strip().split('\n')[0]
        meta["compiler"] = compiler_out
    except Exception as e:
        meta["error"] = f"Failed to collect some metadata: {e}"

    meta["compiler_flags"] = "-O3 -march=native"
    meta["cpp_std"] = "C++20"
    meta["ts"] = datetime.utcnow().isoformat() + "Z"
    
    try:
        meta["commit"] = run_cmd(["git", "rev-parse", "--short", "HEAD"]).stdout.strip()
        meta["branch"] = run_cmd(["git", "rev-parse", "--abbrev-ref", "HEAD"]).stdout.strip()
    except:
        pass
        
    return meta

def discover_benchmarks():
    """Find all executables in build_linux/benchmarks and tests."""
    benchmarks = []
    search_dirs = [os.path.join("build_linux", "benchmarks"), os.path.join("build_linux", "tests")]
    
    for d in search_dirs:
        full_d = os.path.join(ROOT_DIR, d)
        if os.path.exists(full_d):
            for file in sorted(os.listdir(full_d)):
                filepath = os.path.join(full_d, file)
                if os.path.isfile(filepath) and os.access(filepath, os.X_OK):
                    if file.startswith("bench_"):
                        benchmarks.append(os.path.join(d, file).replace("\\", "/"))
    return benchmarks

def execute_benchmarks(benchmarks):
    results = []
    print(f"\n=== Execute {len(benchmarks)} Benchmarks ===")
    
    for b in benchmarks:
        print(f"Running {b}...")
        res_dict = {
            "name": os.path.basename(b),
            "status": "FAIL",
            "duration_s": 0.0,
            "exit_code": -1,
            "stdout": "",
            "stderr": "",
            "reason": ""
        }
        
        start_time = time.time()
        try:
            cmd = [f"./{b}"]
                
            proc = run_cmd(cmd, timeout=300)
            res_dict["duration_s"] = time.time() - start_time
            res_dict["exit_code"] = proc.returncode
            res_dict["stdout"] = proc.stdout
            res_dict["stderr"] = proc.stderr
            
            if proc.returncode == 0:
                res_dict["status"] = "PASS"
                res_dict["reason"] = "Execution successful"
            else:
                res_dict["reason"] = f"Non-zero exit code ({proc.returncode})"
                
        except subprocess.TimeoutExpired:
            res_dict["duration_s"] = 300.0
            res_dict["reason"] = "Timed out after 300s"
        except Exception as e:
            res_dict["duration_s"] = time.time() - start_time
            res_dict["reason"] = f"Execution exception: {e}"
            
        results.append(res_dict)
        print(f"  -> [{res_dict['status']}] {res_dict['reason']} ({res_dict['duration_s']:.2f}s)")
        
    return results

def main():
    print("=== Linux Bare-Metal Benchmark Automation Suite ===")
    start_total = time.time()
    
    os.makedirs(METRICS_DIR, exist_ok=True)
    os.makedirs(LATEST_DIR, exist_ok=True)
    os.makedirs(LINUX_DIR, exist_ok=True)
    os.makedirs(LINUX_RAW_DIR, exist_ok=True)
    timestamp_str = datetime.utcnow().strftime("%Y-%m-%d_%H-%M-%S")
    archive_dir = os.path.join(ARCHIVE_BASE, timestamp_str)
    os.makedirs(archive_dir, exist_ok=True)
    
    hw_metadata = collect_hardware_metadata()
    for target_dir in [LATEST_DIR, LINUX_DIR]:
        with open(os.path.join(target_dir, "hardware.json"), "w") as f:
            json.dump(hw_metadata, f, indent=2)
        
    benchmarks = discover_benchmarks()
    if not benchmarks:
        print("No benchmarks found! Did you run `ninja` in build_linux?")
        sys.exit(1)
        
    results = execute_benchmarks(benchmarks)
    
    print("\n=== Generating Reports ===")
    for target_dir in [LATEST_DIR, LINUX_DIR]:
        with open(os.path.join(target_dir, "benchmark_results.json"), "w") as f:
            json.dump(results, f, indent=2)
            
        with open(os.path.join(target_dir, "benchmark_results.csv"), "w", newline="") as f:
            writer = csv.writer(f)
            writer.writerow(["Benchmark", "Status", "Duration(s)", "ExitCode", "Reason"])
            for r in results:
                writer.writerow([r["name"], r["status"], f"{r['duration_s']:.2f}", r["exit_code"], r["reason"]])
                
        with open(os.path.join(target_dir, "benchmark.log"), "w", encoding="utf-8") as f_all, \
             open(os.path.join(target_dir, "benchmark_failures.log"), "w", encoding="utf-8") as f_fail:
            for r in results:
                f_all.write(f"=== {r['name']} ({r['status']}) ===\nReason: {r['reason']}\n{r['stdout']}\n{r['stderr']}\n\n")
                if r["status"] != "PASS":
                    f_fail.write(f"=== {r['name']} ===\nReason: {r['reason']}\n\n")
                    
    # Write individual raw outputs to docs/metrics/linux/raw/
    for r in results:
        raw_path = os.path.join(LINUX_RAW_DIR, f"{r['name']}.txt")
        with open(raw_path, "w", encoding="utf-8") as f_raw:
            f_raw.write(r["stdout"])
            if r["stderr"]:
                f_raw.write("\n--- STDERR ---\n" + r["stderr"])
                  
    total_time = time.time() - start_total
    pass_count = sum(1 for r in results if r["status"] == "PASS")
    fail_count = len(results) - pass_count
    
    summary_md = f"""# Bare-Metal Benchmark Summary (Linux)

**Execution Time**: {total_time:.2f}s
**Total Executables**: {len(benchmarks)}
**Passed**: {pass_count}
**Failed**: {fail_count}

## Hardware Context
| Property | Value |
|---|---|
| OS | {hw_metadata.get('os')} |
| Kernel | {hw_metadata.get('kernel')} |
| CPU | {hw_metadata.get('cpu_model')} |
| Compiler | {hw_metadata.get('compiler')} |

## Execution Details
| Benchmark | Status | Duration (s) | Reason |
|---|---|---|---|
"""
    for r in results:
        summary_md += f"| `{r['name']}` | {r['status']} | {r['duration_s']:.2f} | {r['reason']} |\n"
        
    for target_dir in [LATEST_DIR, LINUX_DIR]:
        with open(os.path.join(target_dir, "benchmark_summary.md"), "w", encoding="utf-8") as f:
            f.write(summary_md)
        
    for file in os.listdir(LATEST_DIR):
        src = os.path.join(LATEST_DIR, file)
        if os.path.isfile(src):
            shutil.copy(src, os.path.join(archive_dir, file))
                
    print(f"\nAll files automatically updated in:\n  - {LINUX_DIR}\n  - {LATEST_DIR}")
    sys.exit(0)

if __name__ == "__main__":
    main()
