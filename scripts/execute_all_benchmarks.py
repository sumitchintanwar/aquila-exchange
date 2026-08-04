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

def discover_benchmarks():
    """Discover benchmark executables from benchmarks/CMakeLists.txt"""
    cmake_path = os.path.join(ROOT_DIR, "benchmarks", "CMakeLists.txt")
    benchmarks = []
    try:
        with open(cmake_path, "r") as f:
            content = f.read()
        
        # We can extract words from set(MICRO_BENCHMARKS ...), etc.
        # Or look for `add_executable(bench_...)`
        sets_to_find = ["MICRO_BENCHMARKS", "SOAK_BENCHMARKS", "SYSTEM_BENCHMARKS", "REGRESSION_BENCHMARKS"]
        for s in sets_to_find:
            pattern = re.compile(rf"set\({s}\s+([^)]+)\)", re.MULTILINE)
            match = pattern.search(content)
            if match:
                targets = match.group(1).split()
                for target in targets:
                    if target.startswith("bench_") and target not in benchmarks:
                        benchmarks.append(target)
                        
        # Fallback if specific add_executable are present
        matches = re.findall(r"add_executable\((bench_[^\s]+)\s", content)
        for m in matches:
            if m not in benchmarks:
                benchmarks.append(m)
                
    except Exception as e:
        print(f"Error discovering benchmarks: {e}")
    return benchmarks

def collect_hardware_metadata():
    """Collect hardware metadata"""
    return {
        "cpu_model": platform.processor() or "Unknown CPU",
        "microarch": "Unknown",
        "logical_cpus": os.cpu_count() or 1,
        "physical_cores": os.cpu_count() or 1,
        "smt": "Unknown",
        "base_freq_ghz": 0.0,
        "freq_governor": "Unknown",
        "numa": "Unknown",
        "hugepages": "Unknown",
        "kernel": platform.release(),
        "os": platform.system() + " " + platform.version(),
        "compiler": "clang++ (expected)",
        "compiler_flags": "-O3 -march=native",
        "cpp_std": "C++20",
        "ts": datetime.utcnow().isoformat() + "Z",
        "commit": "unknown",
        "branch": "unknown",
    }

def build_benchmarks():
    """Attempt to build using CMake"""
    print("=== Step 2: Build ===")
    cmake_cmd = ["cmake", "-B", "build", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_CXX_COMPILER=clang++"]
    try:
        res = subprocess.run(cmake_cmd, cwd=ROOT_DIR, capture_output=True, text=True)
        if res.returncode != 0:
            return False, f"CMake configure failed (Exit code {res.returncode}):\n{res.stderr}"
            
        build_cmd = ["cmake", "--build", "build", "-j"]
        res = subprocess.run(build_cmd, cwd=ROOT_DIR, capture_output=True, text=True)
        if res.returncode != 0:
            return False, f"CMake build failed (Exit code {res.returncode}):\n{res.stderr}"
            
        return True, "Build successful"
    except FileNotFoundError:
        return False, "Build failed: cmake is not recognized as a command (FileNotFoundError)."
    except Exception as e:
        return False, f"Build failed with exception: {e}"

def execute_benchmark(target, build_success):
    """Execute a single benchmark and capture metrics"""
    result = {
        "name": target,
        "status": "FAIL",
        "duration_s": 0.0,
        "exit_code": -1,
        "stdout": "",
        "stderr": "",
        "reason": ""
    }
    
    if not build_success:
        result["reason"] = "Build prerequisite failed"
        return result
        
    exe_path = os.path.join(ROOT_DIR, "build", "benchmarks", target)
    if platform.system() == "Windows":
        exe_path += ".exe"
        
    if not os.path.exists(exe_path):
        # Fallback check for regression tests which might be in tests folder? Actually they are in benchmarks/
        result["reason"] = f"Executable not found at {exe_path}"
        return result

    start_time = time.time()
    try:
        proc = subprocess.run([exe_path], capture_output=True, text=True, timeout=600)
        result["duration_s"] = time.time() - start_time
        result["exit_code"] = proc.returncode
        result["stdout"] = proc.stdout
        result["stderr"] = proc.stderr
        
        if proc.returncode == 0:
            result["status"] = "PASS"
            result["reason"] = "Execution successful"
        else:
            result["reason"] = f"Non-zero exit code ({proc.returncode})"
    except subprocess.TimeoutExpired as e:
        result["duration_s"] = 600.0
        result["reason"] = "Timed out after 600s"
    except Exception as e:
        result["duration_s"] = time.time() - start_time
        result["reason"] = f"Execution exception: {e}"
        
    return result

def validate_benchmark(result):
    """Validate output to prevent fabricating or bad data"""
    # For now, we only flag issues in the reason
    if result["status"] == "FAIL":
        return
        
    # Check for NaN or Inf in stdout (rudimentary)
    if re.search(r"(?i)\bnan\b", result["stdout"]) or re.search(r"(?i)\binf\b", result["stdout"]):
        result["status"] = "FAIL"
        result["reason"] = "NaN or Inf detected in output"
        
    # Example logic: check if JSON is valid (if output looks like JSON)
    if result["stdout"].strip().startswith("{"):
        try:
            json.loads(result["stdout"])
        except json.JSONDecodeError:
            result["status"] = "FAIL"
            result["reason"] = "Invalid JSON output"

def main():
    print("=== Aquila Exchange Benchmark Suite Execution ===")
    start_total = time.time()
    
    os.makedirs(METRICS_DIR, exist_ok=True)
    os.makedirs(LATEST_DIR, exist_ok=True)
    
    timestamp_str = datetime.utcnow().strftime("%Y-%m-%d_%H-%M-%S")
    archive_dir = os.path.join(ARCHIVE_BASE, timestamp_str)
    os.makedirs(archive_dir, exist_ok=True)
    
    # Step 1: Discover
    benchmarks = discover_benchmarks()
    print(f"Discovered {len(benchmarks)} benchmarks: {benchmarks}")
    
    # Step 2: Build
    build_success, build_msg = build_benchmarks()
    print(build_msg)
    
    # Step 5: Hardware Context
    hw_metadata = collect_hardware_metadata()
    with open(os.path.join(LATEST_DIR, "hardware.json"), "w") as f:
        json.dump(hw_metadata, f, indent=2)
        
    # Step 3 & 4: Execute and Validate
    results = []
    print("\n=== Step 3 & 4: Execute & Validate ===")
    for b in benchmarks:
        print(f"Running {b}...")
        res = execute_benchmark(b, build_success)
        validate_benchmark(res)
        results.append(res)
        print(f"  -> [{res['status']}] {res['reason']} ({res['duration_s']:.2f}s)")
        
    # Step 6: Generate Output Files
    print("\n=== Step 6: Generate Reports ===")
    
    # JSON results
    with open(os.path.join(LATEST_DIR, "benchmark_results.json"), "w") as f:
        json.dump(results, f, indent=2)
        
    # CSV results
    with open(os.path.join(LATEST_DIR, "benchmark_results.csv"), "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["Benchmark", "Status", "Duration(s)", "ExitCode", "Reason"])
        for r in results:
            writer.writerow([r["name"], r["status"], f"{r['duration_s']:.2f}", r["exit_code"], r["reason"]])
            
    # Logs
    with open(os.path.join(LATEST_DIR, "benchmark.log"), "w") as f_all, \
         open(os.path.join(LATEST_DIR, "benchmark_failures.log"), "w") as f_fail:
         for r in results:
             f_all.write(f"=== {r['name']} ({r['status']}) ===\nReason: {r['reason']}\n{r['stdout']}\n{r['stderr']}\n\n")
             if r["status"] != "PASS":
                 f_fail.write(f"=== {r['name']} ===\nReason: {r['reason']}\n\n")
                 
    # Step 7: Summary Markdown
    total_time = time.time() - start_total
    pass_count = sum(1 for r in results if r["status"] == "PASS")
    fail_count = len(results) - pass_count
    
    summary_md = f"""# Benchmark Suite Summary

**Execution Time**: {total_time:.2f}s
**Total Discovered**: {len(benchmarks)}
**Passed**: {pass_count}
**Failed**: {fail_count}

## Hardware Context
| Property | Value |
|---|---|
| OS | {hw_metadata['os']} |
| CPU | {hw_metadata['cpu_model']} |
| Physical Cores | {hw_metadata['physical_cores']} |

## Execution Details
| Benchmark | Status | Duration (s) | Reason |
|---|---|---|---|
"""
    for r in results:
        summary_md += f"| `{r['name']}` | {r['status']} | {r['duration_s']:.2f} | {r['reason']} |\n"
        
    if not build_success:
        summary_md += f"\n> [!WARNING]\n> **Build Failure**: No benchmarks could be executed due to a build prerequisite failure. Reason: {build_msg}\n"
        
    with open(os.path.join(LATEST_DIR, "benchmark_summary.md"), "w") as f:
        f.write(summary_md)
        
    # Archive files
    for file in os.listdir(LATEST_DIR):
        shutil.copy(os.path.join(LATEST_DIR, file), os.path.join(archive_dir, file))
        
    # Step 8: Append to Regression History
    # We append a mock entry representing the failure/success of the run
    # so that `generate_report.py` sees the history.
    with open(REGRESSION_HISTORY_PATH, "a") as f:
        for r in results:
            if r["status"] == "PASS":
                # Parse stdout for actual values in a real scenario
                pass
            else:
                entry = hw_metadata.copy()
                entry["benchmark"] = r["name"]
                entry["n"] = 0
                entry["p50_ns"] = None
                entry["p99_ns"] = None
                entry["p999_ns"] = None
                entry["p9999_ns"] = None
                entry["error"] = r["reason"]
                f.write(json.dumps(entry) + "\n")
                
    # Step 9: Final Verification
    print("\n=== Final Verification ===")
    print(f"Total benchmarks discovered: {len(benchmarks)}")
    print(f"Benchmarks executed successfully: {pass_count}")
    print(f"Benchmarks failed: {fail_count}")
    print(f"Total execution time: {total_time:.2f}s")
    print(f"Latest Reports: {LATEST_DIR}")
    print(f"Archived Reports: {archive_dir}")
    if fail_count > 0:
        print(f"\nWARNING: {fail_count} benchmarks failed. See benchmark_failures.log for details.")
        
    if not build_success:
        print(f"\nCRITICAL ERROR: Build phase failed. Reason: {build_msg}")
        sys.exit(1)
    elif fail_count > 0:
        sys.exit(1)
    else:
        sys.exit(0)

if __name__ == "__main__":
    main()
