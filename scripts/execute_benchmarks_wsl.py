#!/usr/bin/env python3
import os
import sys
import subprocess
import time
import json
import csv
import re
import platform
import shutil
from datetime import datetime

ROOT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
METRICS_DIR = os.path.join(ROOT_DIR, "docs", "metrics")
LATEST_DIR = os.path.join(METRICS_DIR, "latest")
ARCHIVE_BASE = os.path.join(METRICS_DIR, "archive")
REGRESSION_HISTORY_PATH = os.path.join(METRICS_DIR, "regression_history.jsonl")

def run_wsl(cmd_str, capture=True, timeout=None):
    """Executes a command inside WSL."""
    wsl_cmd = ["wsl", "bash", "-lc", cmd_str]
    if capture:
        return subprocess.run(wsl_cmd, cwd=ROOT_DIR, capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=timeout)
    else:
        return subprocess.run(wsl_cmd, cwd=ROOT_DIR, timeout=timeout)

def check_wsl():
    """Verify WSL is available and get distro info."""
    print("=== Step 1: Detect WSL ===")
    res = subprocess.run(["wsl", "--status"], capture_output=True, text=True, encoding='utf-8', errors='replace')
    if res.returncode != 0:
        print("ERROR: WSL is not available or not properly configured.")
        sys.exit(1)
        
    res = run_wsl("lsb_release -a")
    print(res.stdout)
    if "Ubuntu" not in res.stdout and "Debian" not in res.stdout:
        print("WARNING: Script expects Ubuntu/Debian for apt-get package installation.")

def setup_toolchain():
    """Install required packages inside WSL."""
    print("=== Step 2: Toolchain Setup ===")
    packages = [
        "build-essential", "clang", "clang-tools", "cmake", "ninja-build",
        "pkg-config", "libnuma-dev", "linux-tools-common", "linux-tools-generic",
        "python3", "python3-pip"
    ]
    pkg_str = " ".join(packages)
    print(f"Installing dependencies: {pkg_str}")
    cmd = f"apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y {pkg_str}"
    # Use wsl -u root to bypass sudo password prompt
    wsl_root_cmd = ["wsl", "-u", "root", "bash", "-lc", cmd]
    res = subprocess.run(wsl_root_cmd, cwd=ROOT_DIR, capture_output=True, text=True, encoding='utf-8', errors='replace')
    if res.returncode != 0:
        print(f"WARNING: Dependency installation returned non-zero ({res.returncode}).")
        print(res.stderr)
    else:
        print("Dependencies installed successfully.")

def build_benchmarks():
    """Configure and build the benchmarks inside WSL."""
    print("=== Step 3: Build ===")
    config_cmd = "cmake -G Ninja -B build_wsl -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang++"
    print(f"> {config_cmd}")
    res = run_wsl(config_cmd, capture=True)
    if res.returncode != 0:
        print("ERROR: CMake Configuration failed.")
        print(res.stderr)
        return False

    build_cmd = "cmake --build build_wsl -j$(nproc)" 
    print(f"> {build_cmd}")
    res = run_wsl(build_cmd, capture=True)
    print(res.stdout)
    if res.returncode != 0:
        print(f"WARNING: CMake Build returned {res.returncode}. Some targets may have failed.")
        print(res.stderr)
    else:
        print("Build completed successfully.")
    
    return True

def discover_benchmarks():
    """Find all executables in build_wsl/benchmarks and tests."""
    benchmarks = []
    search_dirs = [os.path.join("build_wsl", "benchmarks"), os.path.join("build_wsl", "tests")]
    
    for d in search_dirs:
        full_d = os.path.join(ROOT_DIR, d)
        if os.path.exists(full_d):
            for file in os.listdir(full_d):
                filepath = os.path.join(full_d, file)
                # Check if it's an executable file (no extension on Linux binaries usually, or just check access)
                if os.path.isfile(filepath) and os.access(filepath, os.X_OK):
                    if file.startswith("bench_"):
                        benchmarks.append(os.path.join(d, file).replace("\\", "/"))
    
    return benchmarks

def collect_hardware_metadata():
    """Collect hardware metadata from WSL."""
    print("=== Collecting Hardware Metadata ===")
    meta = {}
    meta["os"] = run_wsl("lsb_release -ds").stdout.strip()
    meta["kernel"] = run_wsl("uname -r").stdout.strip()
    meta["cpu_model"] = run_wsl("grep 'model name' /proc/cpuinfo | head -1 | cut -d':' -f2").stdout.strip()
    try:
        meta["logical_cpus"] = int(run_wsl("nproc").stdout.strip())
    except:
        meta["logical_cpus"] = 1
    
    meta["physical_cores"] = run_wsl("grep 'cpu cores' /proc/cpuinfo | head -1 | cut -d':' -f2").stdout.strip()
    meta["smt"] = run_wsl("cat /sys/devices/system/cpu/smt/active 2>/dev/null || echo 'Unknown'").stdout.strip()
    meta["base_freq_ghz"] = run_wsl("grep 'cpu MHz' /proc/cpuinfo | head -1 | cut -d':' -f2").stdout.strip()
    meta["freq_governor"] = run_wsl("cat /sys/devices/system/cpu/cpu0/cpufreq/scaling_governor 2>/dev/null || echo 'Unknown'").stdout.strip()
    meta["numa"] = run_wsl("numactl --hardware 2>/dev/null | grep available || echo 'Unknown'").stdout.strip()
    meta["hugepages"] = run_wsl("grep HugePages_Total /proc/meminfo | awk '{print $2}'").stdout.strip()
    
    compiler_out = run_wsl("clang++ --version").stdout.strip().split('\\n')[0]
    meta["compiler"] = compiler_out
    meta["compiler_flags"] = "-O3 -march=native"
    meta["cpp_std"] = "C++20"
    meta["ts"] = datetime.utcnow().isoformat() + "Z"
    
    # Try git
    meta["commit"] = run_wsl("git rev-parse --short HEAD").stdout.strip()
    meta["branch"] = run_wsl("git rev-parse --abbrev-ref HEAD").stdout.strip()
    
    return meta

def validate_benchmark(result):
    if result["status"] == "FAIL":
        return
        
    out = result.get('stdout') or ""
    if out and (re.search(r"(?i)\bnan\b", out) or re.search(r"(?i)\binf\b", out)):
        result["status"] = "FAIL"
        result["reason"] = "NaN or Inf detected"
        
    if out.strip().startswith("{"):
        try:
            json.loads(out)
        except json.JSONDecodeError:
            result["status"] = "FAIL"
            result["reason"] = "Invalid JSON output"

def execute_benchmarks(benchmarks):
    results = []
    print(f"\n=== Step 4 & 5: Execute {len(benchmarks)} Benchmarks ===")
    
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
            # Need to run with ./ because they are in the current dir structure
            cmd = f"./{b}"
            
            # If it's a hardware counter benchmark, we might need sudo or just run it and see
            proc = run_wsl(cmd, timeout=300)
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
            
        validate_benchmark(res_dict)
        results.append(res_dict)
        print(f"  -> [{res_dict['status']}] {res_dict['reason']} ({res_dict['duration_s']:.2f}s)")
        
    return results

def main():
    print("=== WSL Benchmark Automation Suite ===")
    start_total = time.time()
    
    os.makedirs(METRICS_DIR, exist_ok=True)
    os.makedirs(LATEST_DIR, exist_ok=True)
    
    timestamp_str = datetime.utcnow().strftime("%Y-%m-%d_%H-%M-%S")
    archive_dir = os.path.join(ARCHIVE_BASE, timestamp_str)
    os.makedirs(archive_dir, exist_ok=True)
    
    check_wsl()
    setup_toolchain()
    
    hw_metadata = collect_hardware_metadata()
    with open(os.path.join(LATEST_DIR, "hardware.json"), "w") as f:
        json.dump(hw_metadata, f, indent=2)
        
    build_benchmarks()
    
    benchmarks = discover_benchmarks()
    print(f"Discovered {len(benchmarks)} benchmark executables.")
    
    results = execute_benchmarks(benchmarks)
    
    # Reports
    print("\n=== Generating Reports ===")
    with open(os.path.join(LATEST_DIR, "benchmark_results.json"), "w") as f:
        json.dump(results, f, indent=2)
        
    with open(os.path.join(LATEST_DIR, "benchmark_results.csv"), "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Benchmark", "Status", "Duration(s)", "ExitCode", "Reason"])
        for r in results:
            writer.writerow([r["name"], r["status"], f"{r['duration_s']:.2f}", r["exit_code"], r["reason"]])
            
    with open(os.path.join(LATEST_DIR, "benchmark.log"), "w", encoding="utf-8") as f_all, \
         open(os.path.join(LATEST_DIR, "benchmark_failures.log"), "w", encoding="utf-8") as f_fail:
         for r in results:
             f_all.write(f"=== {r['name']} ({r['status']}) ===\nReason: {r['reason']}\n{r['stdout']}\n{r['stderr']}\n\n")
             if r["status"] != "PASS":
                 f_fail.write(f"=== {r['name']} ===\nReason: {r['reason']}\n\n")
                 
    # Summary
    total_time = time.time() - start_total
    pass_count = sum(1 for r in results if r["status"] == "PASS")
    fail_count = len(results) - pass_count
    
    summary_md = f"""# Benchmark Suite Summary (WSL)

**Execution Time**: {total_time:.2f}s
**Total Executables**: {len(benchmarks)}
**Passed**: {pass_count}
**Failed**: {fail_count}

## Hardware Context (WSL)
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
        
    with open(os.path.join(LATEST_DIR, "benchmark_summary.md"), "w", encoding="utf-8") as f:
        f.write(summary_md)
        
    # Archive
    for file in os.listdir(LATEST_DIR):
        shutil.copy(os.path.join(LATEST_DIR, file), os.path.join(archive_dir, file))
        
    # Regression
    with open(REGRESSION_HISTORY_PATH, "a", encoding="utf-8") as f:
        for r in results:
            if r["status"] == "PASS" and r["stdout"].strip().startswith("{"):
                # If output is JSON (e.g. from regression_runner or similar), parse and append
                for line in r["stdout"].splitlines():
                    if line.startswith("{"):
                        try:
                            data = json.loads(line)
                            # Ensure hw context is merged if not present
                            for k, v in hw_metadata.items():
                                if k not in data:
                                    data[k] = v
                            f.write(json.dumps(data) + "\n")
                        except:
                            pass
            elif r["status"] == "PASS":
                # Regular output pass
                entry = hw_metadata.copy()
                entry["benchmark"] = r["name"]
                entry["status"] = "PASS"
                f.write(json.dumps(entry) + "\n")
            else:
                entry = hw_metadata.copy()
                entry["benchmark"] = r["name"]
                entry["status"] = "FAIL"
                entry["error"] = r["reason"]
                f.write(json.dumps(entry) + "\n")
                
    print("\n=== Final Verification ===")
    print(f"Total benchmarks executed: {len(benchmarks)}")
    print(f"Benchmarks executed successfully: {pass_count}")
    print(f"Benchmarks failed: {fail_count}")
    print(f"Total execution time: {total_time:.2f}s")
    print(f"Latest Reports: {LATEST_DIR}")
    print(f"Archived Reports: {archive_dir}")

    sys.exit(0)

if __name__ == "__main__":
    main()
