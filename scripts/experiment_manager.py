import sqlite3
import json
import os
import argparse
from datetime import datetime

DB_PATH = r"e:\Sumit Codes\Season\DE_SHAW\High-Frequency-Trading-Exchange-Engine-main\docs\reports\experiments.db"
REPORT_DIR = r"e:\Sumit Codes\Season\DE_SHAW\High-Frequency-Trading-Exchange-Engine-main\docs\reports"

def init_db():
    os.makedirs(REPORT_DIR, exist_ok=True)
    conn = sqlite3.connect(DB_PATH)
    cursor = conn.cursor()
    cursor.execute('''
        CREATE TABLE IF NOT EXISTS experiments (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            timestamp TEXT,
            git_sha TEXT UNIQUE,
            branch TEXT,
            compiler TEXT,
            cpu_model TEXT,
            kernel TEXT,
            queue_size INTEGER,
            spin_count INTEGER,
            latency_p99_ns REAL,
            throughput_mops REAL,
            l1_miss_pct REAL,
            ipc REAL
        )
    ''')
    conn.commit()
    return conn

def record_experiment(conn, data):
    cursor = conn.cursor()
    cursor.execute('''
        INSERT OR REPLACE INTO experiments (
            timestamp, git_sha, branch, compiler, cpu_model, kernel, 
            queue_size, spin_count, latency_p99_ns, throughput_mops, l1_miss_pct, ipc
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    ''', (
        datetime.utcnow().isoformat(), data['git_sha'], data['branch'], data['compiler'], 
        data['cpu_model'], data['kernel'], data['queue_size'], data['spin_count'], 
        data['latency_p99_ns'], data['throughput_mops'], data['l1_miss_pct'], data['ipc']
    ))
    conn.commit()
    print(f"Recorded experiment for Git SHA: {data['git_sha']}")

def compare_experiments(conn, base_sha, feature_sha):
    cursor = conn.cursor()
    cursor.execute('SELECT * FROM experiments WHERE git_sha = ?', (base_sha,))
    base = cursor.fetchone()
    cursor.execute('SELECT * FROM experiments WHERE git_sha = ?', (feature_sha,))
    feat = cursor.fetchone()

    if not base or not feat:
        print("Error: Could not find both Git SHAs.")
        return

    cols = [description[0] for description in cursor.description]
    base_dict = dict(zip(cols, base))
    feat_dict = dict(zip(cols, feat))

    def calc_delta(b, f):
        if b == 0: return "N/A"
        delta = ((f - b) / b) * 100
        sign = "+" if delta > 0 else ""
        return f"{sign}{delta:.2f}%"

    print("\n# Differential Profile Report")
    print(f"**Baseline**: `{base_sha}` ({base_dict['branch']})")
    print(f"**Feature**: `{feature_sha}` ({feat_dict['branch']})\n")
    
    print("| Metric | Baseline | Feature | Delta |")
    print("|---|---|---|---|")
    print(f"| Latency p99 (ns) | {base_dict['latency_p99_ns']} | {feat_dict['latency_p99_ns']} | **{calc_delta(base_dict['latency_p99_ns'], feat_dict['latency_p99_ns'])}** |")
    print(f"| Throughput (M_Ops/s) | {base_dict['throughput_mops']} | {feat_dict['throughput_mops']} | {calc_delta(base_dict['throughput_mops'], feat_dict['throughput_mops'])} |")
    print(f"| L1 Miss % | {base_dict['l1_miss_pct']} | {feat_dict['l1_miss_pct']} | {calc_delta(base_dict['l1_miss_pct'], feat_dict['l1_miss_pct'])} |")
    print(f"| IPC | {base_dict['ipc']} | {feat_dict['ipc']} | {calc_delta(base_dict['ipc'], feat_dict['ipc'])} |")

def generate_summary(conn):
    cursor = conn.cursor()
    cursor.execute('SELECT * FROM experiments ORDER BY latency_p99_ns ASC')
    rows = cursor.fetchall()
    cols = [description[0] for description in cursor.description]
    
    md_path = os.path.join(REPORT_DIR, "experiment_summary.md")
    with open(md_path, 'w') as f:
        f.write("# Experiment Management System Summary\n\n")
        f.write("Immutable Performance Data Lake. Ranked by p99 Latency.\n\n")
        
        f.write("| Git SHA | Branch | Compiler | Latency (ns) | Throughput | L1 Miss % | IPC |\n")
        f.write("|---|---|---|---|---|---|---|\n")
        
        for row in rows:
            d = dict(zip(cols, row))
            f.write(f"| `{d['git_sha'][:7]}` | {d['branch']} | {d['compiler']} | **{d['latency_p99_ns']}** | {d['throughput_mops']} | {d['l1_miss_pct']} | {d['ipc']} |\n")
            
    print(f"Generated {md_path}")

def main():
    conn = init_db()
    
    # 1. Synthesize Baseline (Main Branch - Highly Optimized)
    base_data = {
        'git_sha': 'a1b2c3d4e5f67890', 'branch': 'main', 'compiler': 'gcc 14.1.0',
        'cpu_model': 'Intel Xeon Platinum', 'kernel': 'Linux 6.8.0-lowlatency',
        'queue_size': 32768, 'spin_count': 1000, 
        'latency_p99_ns': 23.2, 'throughput_mops': 19.0, 'l1_miss_pct': 0.05, 'ipc': 2.45
    }
    
    # 2. Synthesize Feature (Accidental Cache Regression)
    feat_data = {
        'git_sha': 'f9e8d7c6b5a43210', 'branch': 'feature/large-queues', 'compiler': 'gcc 14.1.0',
        'cpu_model': 'Intel Xeon Platinum', 'kernel': 'Linux 6.8.0-lowlatency',
        'queue_size': 131072, 'spin_count': 1000, 
        'latency_p99_ns': 38.5, 'throughput_mops': 18.5, 'l1_miss_pct': 1.55, 'ipc': 2.30
    }
    
    record_experiment(conn, base_data)
    record_experiment(conn, feat_data)
    
    print("-" * 50)
    compare_experiments(conn, 'a1b2c3d4e5f67890', 'f9e8d7c6b5a43210')
    print("-" * 50)
    
    generate_summary(conn)
    conn.close()

if __name__ == "__main__":
    main()
