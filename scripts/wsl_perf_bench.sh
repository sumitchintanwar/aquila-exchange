#!/usr/bin/env bash
# ─────────────────────────────────────────────────────────────────────────────
# HFT Exchange Engine — WSL Benchmark + perf stat Runner
# Compiles standalone benchmarks under Linux GCC with -O3 -march=native,
# then runs each under `perf stat` to capture real hardware PMU counters.
# ─────────────────────────────────────────────────────────────────────────────
set -euo pipefail

WINDOWS_ROOT="/mnt/e/Sumit Codes/Season/DE_SHAW/High-Frequency-Trading-Exchange-Engine-main"
CORE="$WINDOWS_ROOT/core"
OUT_DIR="$WINDOWS_ROOT/reports"
PERF_OUT="$OUT_DIR/perf_results.txt"

mkdir -p "$OUT_DIR"

CXX="g++"
CXXFLAGS="-O3 -std=c++20 -march=native -I$CORE"

BENCHMARKS=(
    "bench_order_book.cpp"
    "bench_simulator.cpp"
    "bench_validator.cpp"
)

# Check perf availability
check_perf() {
    if ! command -v perf &>/dev/null; then
        echo "[WARNING] perf not found. Install with: sudo apt-get install linux-tools-generic"
        return 1
    fi
    # Test that perf can actually access hardware counters
    if ! perf stat -e cycles true 2>/dev/null; then
        echo "[WARNING] perf hardware counters may be restricted."
        echo "  Try: echo 0 | sudo tee /proc/sys/kernel/perf_event_paranoid"
        return 1
    fi
    return 0
}

run_benchmark() {
    local src="$1"
    local name="${src%.cpp}"
    local exe="/tmp/${name}.elf"

    echo ""
    echo "════════════════════════════════════════════════════════════"
    echo "  BENCHMARK: $name"
    echo "════════════════════════════════════════════════════════════"

    echo "  Compiling..."
    if ! $CXX $CXXFLAGS "$CORE/$src" -o "$exe" 2>&1; then
        echo "  [COMPILE ERROR] $name"
        return 1
    fi

    echo "  Running bare (timing)..."
    echo ""
    "$exe"

    echo ""
    echo "  Running under perf stat (hardware counters)..."
    echo ""

    # Suppress perf_event_open warnings, capture stderr (perf output) to both terminal and file
    perf stat \
        -e cycles,instructions,cache-references,cache-misses,branch-instructions,branch-misses,dTLB-loads,dTLB-load-misses,LLC-loads,LLC-load-misses \
        --log-fd 1 \
        "$exe" 2>&1 | tee -a "$PERF_OUT"

    rm -f "$exe"
}

echo "HFT Exchange Engine — WSL perf stat Benchmark Run" | tee "$PERF_OUT"
echo "Timestamp: $(date -u '+%Y-%m-%d %H:%M:%S UTC')" | tee -a "$PERF_OUT"
echo "Host: $(uname -srm)" | tee -a "$PERF_OUT"
echo "GCC: $($CXX --version | head -1)" | tee -a "$PERF_OUT"
echo "" | tee -a "$PERF_OUT"

# Try to lower paranoia level for this session (may need sudo)
PARANOIA=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo "unknown")
echo "perf_event_paranoid: $PARANOIA" | tee -a "$PERF_OUT"

if [ "$PARANOIA" -gt 1 ] 2>/dev/null; then
    echo "  [INFO] perf_event_paranoid=$PARANOIA — hardware counters may be limited."
    echo "  To enable full PMU access: echo 1 | sudo tee /proc/sys/kernel/perf_event_paranoid"
fi
echo "" | tee -a "$PERF_OUT"

for bench in "${BENCHMARKS[@]}"; do
    run_benchmark "$bench" 2>&1 | tee -a "$PERF_OUT"
done

echo "" | tee -a "$PERF_OUT"
echo "════════════════════════════════════════════════════════════" | tee -a "$PERF_OUT"
echo "  perf results written to: $PERF_OUT" | tee -a "$PERF_OUT"
echo "════════════════════════════════════════════════════════════" | tee -a "$PERF_OUT"
