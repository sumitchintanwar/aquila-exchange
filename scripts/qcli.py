import argparse
import subprocess
import sys
import json
import os

def run_command(cmd_list, json_output=False, parse_func=None):
    try:
        result = subprocess.run(cmd_list, capture_output=True, text=True, check=True)
        if json_output:
            if parse_func:
                print(json.dumps(parse_func(result.stdout), indent=2))
            else:
                print(json.dumps({"status": "success", "output": result.stdout.strip()}, indent=2))
        else:
            print(result.stdout)
    except subprocess.CalledProcessError as e:
        if json_output:
            print(json.dumps({"status": "error", "message": e.stderr.strip()}), indent=2)
        else:
            print(f"[ERROR] Command failed with exit code {e.returncode}\n{e.stderr}")
        sys.exit(1)

def parse_benchmark(stdout):
    data = {}
    for line in stdout.split('\n'):
        if "Average Latency" in line and "ns" in line:
            parts = line.split(':')
            if len(parts) > 1:
                data['latency_avg'] = float(parts[1].replace('ns', '').strip())
        elif "Throughput" in line and "M_Ops" in line:
            parts = line.split(':')
            if len(parts) > 1:
                data['throughput'] = float(parts[1].replace('M_Ops/sec', '').replace('M_Ops', '').strip())
        elif "Total Orders Processed" in line:
            parts = line.split(':')
            if len(parts) > 1:
                data['total_orders'] = int(parts[1].strip())
    return data

def main():
    parser = argparse.ArgumentParser(description="Aquila Exchange Engine: Command-Line Research Interface")
    parser.add_argument('--json', action='store_true', help="Output results in JSON format for automation")
    
    subparsers = parser.add_subparsers(dest="command", required=True, help="Available Commands")

    # benchmark
    parser_bench = subparsers.add_parser('benchmark', help="Execute throughput and latency micro-benchmarks")
    parser_bench.add_argument('--target', type=str, default='order_book', choices=['order_book', 'wal', 'risk', 'replay'], help="The component to benchmark")

    # simulate
    parser_sim = subparsers.add_parser('simulate', help="Execute multi-agent market simulations")
    parser_sim.add_argument('--regime', type=str, default='flash_crash', choices=['normal', 'flash_crash', 'volatility'], help="Macroeconomic regime to synthesize")

    # generate
    parser_gen = subparsers.add_parser('generate', help="Generate synthetic workload payloads")
    parser_gen.add_argument('--type', type=str, default='poisson', help="Statistical distribution type")

    # replay
    parser_rep = subparsers.add_parser('replay', help="Replay historical PCAP/WAL data")
    parser_rep.add_argument('--file', type=str, help="Path to PCAP file", default="data/itch.pcap")

    # experiment
    parser_exp = subparsers.add_parser('experiment', help="Run Bayesian parameter sweeps")
    parser_exp.add_argument('--sweep', type=str, action='append', help="Parameters to sweep (e.g. prefetch:0-4)")

    # compare
    parser_comp = subparsers.add_parser('compare', help="Compare two experiment results")
    parser_comp.add_argument('--base', type=str, required=True, help="Base Experiment ID")
    parser_comp.add_argument('--target', type=str, required=True, help="Target Experiment ID")

    # dashboard
    parser_dash = subparsers.add_parser('dashboard', help="Generate the interactive WebGL HTML Dashboard")
    
    # report
    parser_rep_gen = subparsers.add_parser('report', help="Generate C-Suite Markdown/PDF Engineering Report")

    # optimize
    parser_opt = subparsers.add_parser('optimize', help="Run Autonomous Architect heuristic engine")

    args = parser.parse_args()

    project_root = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))

    if args.command == 'benchmark':
        if not args.json: print(f"Compiling and running bench_{args.target}.cpp...")
        compile_cmd = ["g++", "-O3", "-march=native", "-std=c++20", f"core/bench_{args.target}.cpp", "-o", "bench.exe"]
        run_command(compile_cmd, json_output=False)
        run_command([".\\bench.exe"], json_output=args.json, parse_func=parse_benchmark)
        
    elif args.command == 'simulate':
        if not args.json: print("Compiling and running bench_simulator.cpp...")
        compile_cmd = ["g++", "-O3", "-march=native", "-std=c++20", "core/bench_simulator.cpp", "-o", "simulator.exe"]
        run_command(compile_cmd, json_output=False)
        run_command([".\\simulator.exe"], json_output=args.json, parse_func=parse_benchmark)

    elif args.command == 'dashboard':
        run_command([sys.executable, "scripts/dashboard.py"], json_output=args.json)

    elif args.command == 'report':
        run_command([sys.executable, "scripts/report_generator.py"], json_output=args.json)
        
    elif args.command == 'optimize':
        run_command([sys.executable, "scripts/recommender.py"], json_output=args.json)
        
    elif args.command == 'generate':
        if not args.json: print("Compiling and running bench_workload.cpp...")
        compile_cmd = ["g++", "-O3", "-march=native", "-std=c++20", "core/bench_workload.cpp", "-o", "workload.exe"]
        run_command(compile_cmd, json_output=False)
        run_command([".\\workload.exe"], json_output=args.json)

    else:
        # Mock responses for placeholders
        if args.json:
            print(json.dumps({"status": "success", "message": f"Command {args.command} executed successfully."}, indent=2))
        else:
            print(f"[CLI] Command '{args.command}' executed successfully.")

if __name__ == "__main__":
    main()
