#!/bin/bash
# setup_profiler.sh
# Downloads the necessary Brendan Gregg FlameGraph tools for the profiling pipeline.

set -e

DIR="$( cd "$( dirname "${BASH_SOURCE[0]}" )" && pwd )"
TOOLS_DIR="$DIR/../tools"

echo "[*] Setting up FlameGraph profiling tools..."

mkdir -p "$TOOLS_DIR"
cd "$TOOLS_DIR"

if [ -d "FlameGraph" ]; then
    echo "[*] FlameGraph repository already exists in $TOOLS_DIR/FlameGraph."
    echo "[*] Pulling latest changes..."
    cd FlameGraph
    git pull
else
    echo "[*] Cloning Brendan Gregg's FlameGraph repository..."
    git clone https://github.com/brendangregg/FlameGraph.git
fi

echo "[*] Profiling tools setup complete. You can now execute run_profiling.sh"
