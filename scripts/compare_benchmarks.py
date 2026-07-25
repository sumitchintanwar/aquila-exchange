import json
import sys
import argparse
import csv

def load_json(filepath):
    with open(filepath, 'r') as f:
        return json.load(f)

def extract_metrics(bench):
    counters = bench.get('counters', {})
    cpu_time = bench.get('cpu_time', 0.0)
    ops = bench.get('items_per_second', (1e9 / cpu_time) if cpu_time > 0 else 0)
    return {
        'cpu_time': cpu_time,
        'ops': ops,
        'ipc': counters.get('IPC', 0.0),
        'l1d': counters.get('L1D_Misses', 0.0),
        'branch': counters.get('Branch_Misses', 0.0)
    }

def calc_delta(baseline_val, target_val):
    if baseline_val == 0:
        return 0.0 if target_val == 0 else float('inf')
    return ((target_val - baseline_val) / baseline_val) * 100.0

def main():
    parser = argparse.ArgumentParser(description="A/B Benchmark Diff Engine")
    parser.add_argument("baseline", help="Baseline JSON (e.g. from main branch)")
    parser.add_argument("target", help="Target JSON (e.g. from current PR)")
    parser.add_argument("--md", default="diff.md", help="Markdown output path")
    parser.add_argument("--html", default="diff.html", help="HTML output path")
    parser.add_argument("--csv", default="diff.csv", help="CSV output path")
    parser.add_argument("--fail-on", type=float, default=2.0, help="Fail CI if latency regression exceeds X%")
    parser.add_argument("--noise-floor", type=float, default=1.0, help="Ignore delta if absolute % shift is < X%")
    
    args = parser.parse_args()
    
    try:
        base_data = load_json(args.baseline)
        targ_data = load_json(args.target)
    except Exception as e:
        print(f"[!] FATAL: Failed to load JSON files: {e}")
        sys.exit(1)
        
    base_map = {b['name']: extract_metrics(b) for b in base_data.get('benchmarks', [])}
    targ_map = {b['name']: extract_metrics(b) for b in targ_data.get('benchmarks', [])}
    
    comparisons = []
    has_fatal_regression = False
    
    for name, b_metrics in base_map.items():
        if name not in targ_map:
            continue # Graceful ignore
        
        t_metrics = targ_map[name]
        
        # Calculate Deltas
        lat_delta = calc_delta(b_metrics['cpu_time'], t_metrics['cpu_time'])
        ops_delta = calc_delta(b_metrics['ops'], t_metrics['ops'])
        ipc_delta = calc_delta(b_metrics['ipc'], t_metrics['ipc'])
        l1d_delta = calc_delta(b_metrics['l1d'], t_metrics['l1d'])
        br_delta = calc_delta(b_metrics['branch'], t_metrics['branch'])
        
        # Significance Check (Noise Floor)
        is_significant = abs(lat_delta) >= args.noise_floor
        
        # Regression Logic (CPU Time went up by more than fail threshold)
        is_regression = lat_delta > args.fail_on
        if is_regression:
            has_fatal_regression = True
            
        comparisons.append({
            'name': name,
            'base': b_metrics,
            'targ': t_metrics,
            'deltas': {
                'lat': lat_delta,
                'ops': ops_delta,
                'ipc': ipc_delta,
                'l1d': l1d_delta,
                'br': br_delta
            },
            'significant': is_significant,
            'regression': is_regression
        })
        
    # --- Generate Outputs ---
    
    # 1. CSV
    with open(args.csv, 'w', newline='') as f:
        writer = csv.writer(f)
        writer.writerow(['Benchmark', 'Metric', 'Baseline', 'Target', 'Delta %', 'Significant', 'Regression'])
        for c in comparisons:
            writer.writerow([c['name'], 'Latency(ns)', c['base']['cpu_time'], c['targ']['cpu_time'], f"{c['deltas']['lat']:.2f}", c['significant'], c['regression']])
            writer.writerow([c['name'], 'OPS', c['base']['ops'], c['targ']['ops'], f"{c['deltas']['ops']:.2f}", c['significant'], c['regression']])
            writer.writerow([c['name'], 'IPC', c['base']['ipc'], c['targ']['ipc'], f"{c['deltas']['ipc']:.2f}", c['significant'], c['regression']])
            writer.writerow([c['name'], 'L1d Misses', c['base']['l1d'], c['targ']['l1d'], f"{c['deltas']['l1d']:.2f}", c['significant'], c['regression']])
            writer.writerow([c['name'], 'Branch Misses', c['base']['br'], c['targ']['br'], f"{c['deltas']['br']:.2f}", c['significant'], c['regression']])

    # 2. Markdown
    with open(args.md, 'w') as f:
        f.write("# Benchmark Regression Diff\n\n")
        f.write(f"**Fail Threshold:** +{args.fail_on}% | **Noise Floor:** {args.noise_floor}%\n\n")
        f.write("| Benchmark | Latency Δ | OPS Δ | IPC Δ | L1d Miss Δ | Branch Miss Δ | Status |\n")
        f.write("|-----------|----------:|------:|------:|-----------:|--------------:|--------|\n")
        
        for c in comparisons:
            lat = c['deltas']['lat']
            status_emoji = "🔴" if c['regression'] else ("🟢" if c['significant'] and lat < 0 else "⚪")
            
            f.write(f"| `{c['name']}` ")
            f.write(f"| {lat:+.2f}% ")
            f.write(f"| {c['deltas']['ops']:+.2f}% ")
            f.write(f"| {c['deltas']['ipc']:+.2f}% ")
            f.write(f"| {c['deltas']['l1d']:+.2f}% ")
            f.write(f"| {c['deltas']['br']:+.2f}% ")
            f.write(f"| {status_emoji} |\n")

    # 3. HTML
    with open(args.html, 'w') as f:
        f.write("<html><body style='font-family: sans-serif; background: #0a0a0a; color: #fff;'>")
        f.write("<h2>Benchmark Regression Diff</h2>")
        f.write("<table style='width: 100%; border-collapse: collapse;'>")
        f.write("<tr style='background: #222; text-align: right;'>")
        f.write("<th style='text-align: left; padding: 8px;'>Benchmark</th><th>Latency Δ</th><th>OPS Δ</th><th>IPC Δ</th><th>L1d Δ</th><th>Branch Δ</th>")
        f.write("</tr>")
        
        for c in comparisons:
            lat = c['deltas']['lat']
            row_color = "#ff444433" if c['regression'] else ("#44ff4433" if c['significant'] and lat < 0 else "#222222")
            
            f.write(f"<tr style='background: {row_color}; text-align: right;'>")
            f.write(f"<td style='text-align: left; padding: 8px;'>{c['name']}</td>")
            f.write(f"<td>{lat:+.2f}%</td>")
            f.write(f"<td>{c['deltas']['ops']:+.2f}%</td>")
            f.write(f"<td>{c['deltas']['ipc']:+.2f}%</td>")
            f.write(f"<td>{c['deltas']['l1d']:+.2f}%</td>")
            f.write(f"<td>{c['deltas']['br']:+.2f}%</td>")
            f.write("</tr>")
            
        f.write("</table></body></html>")

    print(f"[*] Diff generated successfully.")
    
    if has_fatal_regression:
        print(f"[!] FATAL REGRESSION DETECTED: Latency delta exceeded +{args.fail_on}%")
        sys.exit(1)
        
    print(f"[*] CI Gatekeeper Passed: No regressions exceeded +{args.fail_on}%")

if __name__ == "__main__":
    main()
