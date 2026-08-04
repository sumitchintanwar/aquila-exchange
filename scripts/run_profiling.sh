#!/bin/bash
# run_profiling.sh
# Automates the execution of Linux perf and Brendan Gregg's FlameGraph pipeline.

set -e

DIR="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
WORKSPACE_DIR="$DIR/.."
BIN_TARGET="${BIN_TARGET:-$WORKSPACE_DIR/build/benchmarks/bench_e2e_pipeline}"
FLAMEGRAPH_DIR="$DIR/../tools/FlameGraph"
OUTPUT_DIR="$DIR/../reports"

echo "[*] Initiating Tier-1 Market Makers HFT Profiling Pipeline..."

# 1. Validation Checks
if ! command -v perf &> /dev/null; then
    echo "[!] ERROR: 'perf' command not found."
    echo "[!] Profiling requires a native Linux environment or WSL2."
    exit 1
fi

if [ ! -f "$BIN_TARGET" ]; then
    echo "[!] ERROR: Benchmark binary not found at $BIN_TARGET"
    echo "[!] Please run CMake and compile the bench_suite target first."
    exit 1
fi

if [ ! -d "$FLAMEGRAPH_DIR" ]; then
    echo "[!] ERROR: FlameGraph tools not found."
    echo "[!] Please run setup_profiler.sh first."
    exit 1
fi

mkdir -p "$OUTPUT_DIR"
cd "$OUTPUT_DIR"

# 2. Trace Capture
echo "[*] Capturing call graphs at 999Hz..."
# We run perf record with -g for call graphs and -F 999 for high-frequency sampling
perf record -F 999 -g -- "$BIN_TARGET"

# 3. CLI Hotspot Analysis
echo "[*] Generating CLI Hotspot Report..."
perf report --stdio > hotspot_analysis.txt
echo "[*] -> hotspot_analysis.txt generated."

# 4. FlameGraph Serialization
echo "[*] Serializing perf.data..."
perf script > out.perf

echo "[*] Collapsing stack traces..."
"$FLAMEGRAPH_DIR/stackcollapse-perf.pl" out.perf > out.folded

echo "[*] Rendering FlameGraph SVG..."
"$FLAMEGRAPH_DIR/flamegraph.pl" out.folded > benchmark_flamegraph.svg
echo "[*] -> benchmark_flamegraph.svg generated."

# 5. Cleanup
echo "[*] Cleaning up intermediate trace files..."
rm out.perf out.folded perf.data

echo "[*] Profiling complete! Open $OUTPUT_DIR/benchmark_flamegraph.svg in any web browser."
