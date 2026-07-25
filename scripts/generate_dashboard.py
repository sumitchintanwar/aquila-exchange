import json
import sys
import argparse
from datetime import datetime

HTML_TEMPLATE = """
<!DOCTYPE html>
<html lang="en">
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Tier-1 Market Makers HFT Performance Dashboard</title>
    <script src="https://cdn.jsdelivr.net/npm/chart.js"></script>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background: #0a0a0a; color: #fff; margin: 0; padding: 20px; }
        .header { text-align: center; border-bottom: 2px solid #333; padding-bottom: 20px; margin-bottom: 20px; }
        .header h1 { margin: 0; color: #00d2ff; }
        .controls { display: flex; justify-content: center; gap: 20px; margin-bottom: 30px; }
        select { background: #222; color: #fff; border: 1px solid #444; padding: 10px; font-size: 16px; border-radius: 4px; }
        .grid { display: grid; grid-template-columns: 1fr 1fr; gap: 20px; }
        .card { background: #151515; border: 1px solid #333; border-radius: 8px; padding: 20px; box-shadow: 0 4px 6px rgba(0,0,0,0.3); }
        .card h3 { margin-top: 0; color: #ccc; text-align: center; }
        canvas { width: 100% !important; height: 350px !important; }
        .table-container { margin-top: 30px; }
        table { width: 100%; border-collapse: collapse; background: #151515; }
        th, td { border: 1px solid #333; padding: 12px; text-align: right; }
        th { background: #222; color: #00d2ff; text-align: center; }
    </style>
</head>
<body>

<div class="header">
    <h1>Sub-Microsecond Telemetry Dashboard</h1>
    <p>Historical Regression Tracking & PMU Analytics</p>
</div>

<div class="controls">
    <label for="benchmarkSelect" style="align-self: center; font-size: 18px;">Target Benchmark: </label>
    <select id="benchmarkSelect"></select>
</div>

<div class="grid">
    <div class="card">
        <h3>Latency Explorer (CPU ns)</h3>
        <canvas id="latencyChart"></canvas>
    </div>
    <div class="card">
        <h3>Throughput (OPS)</h3>
        <canvas id="throughputChart"></canvas>
    </div>
    <div class="card">
        <h3>PMU Microarchitecture (IPC vs Misses)</h3>
        <canvas id="pmuRadarChart"></canvas>
    </div>
    <div class="card">
        <h3>Jitter / Variance</h3>
        <canvas id="varianceChart"></canvas>
    </div>
</div>

<div class="table-container">
    <table id="dataTable">
        <thead>
            <tr>
                <th>Run Label</th>
                <th>CPU Time (ns)</th>
                <th>Throughput (OPS)</th>
                <th>IPC</th>
                <th>L1d Misses</th>
                <th>Branch Misses</th>
            </tr>
        </thead>
        <tbody></tbody>
    </table>
</div>

<script>
// --- INJECTED DATA FROM PYTHON ---
const RAW_DATA = {{INJECTED_JSON}};
// ---------------------------------

let currentBenchmark = "";
let charts = {};

function initDashboard() {
    const select = document.getElementById('benchmarkSelect');
    
    // Extract unique benchmark names
    const benchNames = new Set();
    RAW_DATA.forEach(run => {
        run.benchmarks.forEach(b => benchNames.add(b.name));
    });
    
    benchNames.forEach(name => {
        const option = document.createElement('option');
        option.value = name;
        option.text = name;
        select.appendChild(option);
    });
    
    if (benchNames.size > 0) {
        currentBenchmark = Array.from(benchNames)[0];
        updateCharts();
    }
    
    select.addEventListener('change', (e) => {
        currentBenchmark = e.target.value;
        updateCharts();
    });
}

function extractSeries(metricKey) {
    const labels = [];
    const data = [];
    
    RAW_DATA.forEach((run, idx) => {
        labels.push(run.label || `Run ${idx+1}`);
        const bench = run.benchmarks.find(b => b.name === currentBenchmark);
        if (bench) {
            let val = bench[metricKey];
            if (val === undefined && bench.counters) {
                val = bench.counters[metricKey];
            }
            // For ops, we calculate it if missing
            if (metricKey === 'items_per_second' && val === undefined) {
                val = bench.cpu_time > 0 ? (1e9 / bench.cpu_time) : 0;
            }
            data.push(val || 0);
        } else {
            data.push(0);
        }
    });
    
    return { labels, data };
}

function renderChart(canvasId, type, label, metricKey, color) {
    const ctx = document.getElementById(canvasId).getContext('2d');
    const series = extractSeries(metricKey);
    
    if (charts[canvasId]) {
        charts[canvasId].destroy();
    }
    
    charts[canvasId] = new Chart(ctx, {
        type: type,
        data: {
            labels: series.labels,
            datasets: [{
                label: label,
                data: series.data,
                borderColor: color,
                backgroundColor: color + '33',
                borderWidth: 2,
                fill: type === 'line'
            }]
        },
        options: {
            responsive: true,
            maintainAspectRatio: false,
            scales: {
                y: { beginAtZero: true, grid: { color: '#333' } },
                x: { grid: { color: '#333' } }
            },
            plugins: { legend: { labels: { color: '#fff' } } }
        }
    });
}

function renderRadar() {
    const ctx = document.getElementById('pmuRadarChart').getContext('2d');
    const labels = [];
    const datasets = [];
    
    const colors = ['#ff0055', '#00d2ff', '#00ffaa', '#ffaa00'];
    
    RAW_DATA.forEach((run, idx) => {
        labels.push(run.label || `Run ${idx+1}`);
        const bench = run.benchmarks.find(b => b.name === currentBenchmark);
        if (bench) {
            const counters = bench.counters || {};
            const ipc = counters.IPC || 0;
            // Normalize misses to fit on same relative scale as IPC for visual comparison
            // (In a real system, you'd plot raw numbers or dual axis, here we plot absolute)
            const l1d = counters.L1D_Misses || 0;
            const bmiss = counters.Branch_Misses || 0;
            
            datasets.push({
                label: run.label || `Run ${idx+1}`,
                data: [ipc * 100, l1d, bmiss], // IPC scaled x100 for visibility alongside misses
                borderColor: colors[idx % colors.length],
                backgroundColor: colors[idx % colors.length] + '33'
            });
        }
    });
    
    if (charts['pmuRadarChart']) charts['pmuRadarChart'].destroy();
    
    charts['pmuRadarChart'] = new Chart(ctx, {
        type: 'radar',
        data: {
            labels: ['IPC (x100)', 'L1d Misses', 'Branch Misses'],
            datasets: datasets
        },
        options: {
            responsive: true,
            maintainAspectRatio: false,
            scales: { r: { grid: { color: '#555' }, angleLines: { color: '#555' }, pointLabels: { color: '#fff' } } },
            plugins: { legend: { labels: { color: '#fff' } } }
        }
    });
}

function updateTable() {
    const tbody = document.querySelector('#dataTable tbody');
    tbody.innerHTML = '';
    
    RAW_DATA.forEach((run, idx) => {
        const bench = run.benchmarks.find(b => b.name === currentBenchmark);
        if (bench) {
            const tr = document.createElement('tr');
            const counters = bench.counters || {};
            
            const ops = bench.items_per_second || (bench.cpu_time > 0 ? 1e9 / bench.cpu_time : 0);
            const ipc = counters.IPC || 0;
            const l1d = counters.L1D_Misses || 0;
            const bmiss = counters.Branch_Misses || 0;
            
            tr.innerHTML = `
                <td style="text-align:center;">${run.label || `Run ${idx+1}`}</td>
                <td>${bench.cpu_time.toFixed(2)}</td>
                <td>${ops.toLocaleString(undefined, {maximumFractionDigits:0})}</td>
                <td>${ipc.toFixed(2)}</td>
                <td>${l1d}</td>
                <td>${bmiss}</td>
            `;
            tbody.appendChild(tr);
        }
    });
}

function updateCharts() {
    renderChart('latencyChart', 'line', 'CPU Time (ns)', 'cpu_time', '#ff0055');
    renderChart('throughputChart', 'bar', 'Throughput (OPS)', 'items_per_second', '#00d2ff');
    renderChart('varianceChart', 'line', 'Time Variance', 'time_unit', '#00ffaa'); // Placeholder for actual variance if tracked
    renderRadar();
    updateTable();
}

window.onload = initDashboard;
</script>
</body>
</html>
"""

def main():
    parser = argparse.ArgumentParser(description="Generate Interactive Performance Dashboard")
    parser.add_argument("inputs", nargs='+', help="One or more Google Benchmark JSON files")
    parser.add_argument("--out", default="dashboard.html", help="Output HTML file path")
    args = parser.parse_args()
    
    aggregated_data = []
    
    for idx, fpath in enumerate(args.inputs):
        with open(fpath, 'r') as f:
            try:
                data = json.load(f)
                # Attach a label based on the file name or timestamp
                data['label'] = fpath.split('/')[-1].replace('.json', '')
                aggregated_data.append(data)
            except Exception as e:
                print(f"Error parsing {fpath}: {e}")
                
    json_payload = json.dumps(aggregated_data)
    final_html = HTML_TEMPLATE.replace("{{INJECTED_JSON}}", json_payload)
    
    with open(args.out, 'w') as f:
        f.write(final_html)
        
    print(f"[*] Dashboard successfully generated: {args.out}")
    print(f"[*] Loaded {len(aggregated_data)} historical benchmark run(s).")
    print("[*] Open the HTML file in any web browser to view interactive telemetry.")

if __name__ == "__main__":
    main()
