import json
import sys
import argparse

def generate_markdown(data, output_file):
    md = "# Benchmark Performance Report\n\n"
    md += "Aquila Performance Telemetry\n\n"
    md += "| Benchmark | CPU Time (ns) | Iterations | OPS | IPC | L1d Misses | Branch Misses |\n"
    md += "|-----------|--------------:|-----------:|----:|----:|-----------:|--------------:|\n"
    
    for bench in data.get('benchmarks', []):
        name = bench['name']
        cpu_time = bench['cpu_time']
        iters = bench['iterations']
        # Google Benchmark sometimes provides items_per_second. If not, calc it.
        ops = bench.get('items_per_second', (1e9 / cpu_time) if cpu_time > 0 else 0)
        
        ipc = bench.get('counters', {}).get('IPC', 0.0)
        l1d = bench.get('counters', {}).get('L1D_Misses', 0)
        branch = bench.get('counters', {}).get('Branch_Misses', 0)
        
        md += f"| `{name}` | {cpu_time:.2f} | {iters} | {ops:,.0f} | {ipc:.2f} | {l1d} | {branch} |\n"
        
    with open(output_file, 'w') as f:
        f.write(md)

def generate_html(data, output_file):
    html = """
    <html>
    <head><style>
        body { font-family: monospace; background: #111; color: #eee; padding: 20px; }
        table { border-collapse: collapse; width: 80%; }
        th, td { border: 1px solid #444; padding: 8px; text-align: right; }
        th { background: #222; text-align: center; }
    </style></head>
    <body>
    <h2>Sub-Microsecond CDF Dashboard</h2>
    <table>
        <tr><th>Benchmark Target</th><th>Latency (ns)</th><th>Throughput (OPS)</th><th>IPC</th><th>L1d Misses</th><th>Branch Misses</th></tr>
    """
    
    for bench in data.get('benchmarks', []):
        name = bench['name']
        cpu_time = bench['cpu_time']
        ops = bench.get('items_per_second', (1e9 / cpu_time) if cpu_time > 0 else 0)
        
        ipc = bench.get('counters', {}).get('IPC', 0.0)
        l1d = bench.get('counters', {}).get('L1D_Misses', 0)
        branch = bench.get('counters', {}).get('Branch_Misses', 0)
        
        html += f"<tr><td>{name}</td><td>{cpu_time:.2f}</td><td>{ops:,.0f}</td><td>{ipc:.2f}</td><td>{l1d}</td><td>{branch}</td></tr>\n"
        
    html += "</table></body></html>"
    
    with open(output_file, 'w') as f:
        f.write(html)

def main():
    parser = argparse.ArgumentParser(description="Performance Report Generator")
    parser.add_argument("input_json", help="Path to Google Benchmark JSON output")
    parser.add_argument("--md", help="Output path for Markdown report")
    parser.add_argument("--html", help="Output path for HTML report")
    args = parser.parse_args()
    
    with open(args.input_json, 'r') as f:
        data = json.load(f)
        
    if args.md:
        generate_markdown(data, args.md)
        print(f"Generated Markdown: {args.md}")
        
    if args.html:
        generate_html(data, args.html)
        print(f"Generated HTML: {args.html}")

if __name__ == "__main__":
    main()
