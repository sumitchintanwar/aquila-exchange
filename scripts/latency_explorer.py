import os
import random
import plotly.graph_objects as go
from plotly.subplots import make_subplots

REPORT_DIR = r"e:\Sumit Codes\Season\DE_SHAW\High-Frequency-Trading-Exchange-Engine-main\docs\reports"
OUTPUT_FILE = os.path.join(REPORT_DIR, "latency_explorer.html")

def synthesize_telemetry():
    """Generates synthetic high-resolution telemetry data for the dashboard."""
    print("Synthesizing nanosecond telemetry datasets...")
    
    timestamps = list(range(1000))
    
    # Baseline (Highly optimized, mostly L1 hits, small queue)
    base_latency = []
    base_queue = []
    
    # Feature (Poorly optimized, L2 misses, queue saturation anomaly)
    feat_latency = []
    feat_queue = []
    
    for i in timestamps:
        # Baseline is stable around 25ns
        base_queue.append(random.randint(0, 10))
        base_latency.append(25.0 + random.uniform(-2, 2))
        
        # Feature has a bimodal distribution and a massive spike at T=500
        if 480 < i < 550:
            # The Network Micro-Burst anomaly (Proving Little's Law)
            q_depth = int(32768 * (1 - (abs(515 - i) / 35)))
            feat_queue.append(max(0, q_depth))
            feat_latency.append(25.0 + (feat_queue[-1] * 0.015)) # Queue saturation causes latency
        else:
            feat_queue.append(random.randint(0, 50))
            # Bimodal distribution (Some L1 hits, some L2 misses)
            if random.random() > 0.8:
                feat_latency.append(85.0 + random.uniform(0, 10)) # L2 Miss
            else:
                feat_latency.append(28.0 + random.uniform(-2, 3)) # L1 Hit
                
    return timestamps, base_latency, base_queue, feat_latency, feat_queue

def calculate_percentiles(data):
    sorted_data = sorted(data)
    n = len(sorted_data)
    p50 = sorted_data[int(n * 0.50)]
    p90 = sorted_data[int(n * 0.90)]
    p99 = sorted_data[int(n * 0.99)]
    p999 = sorted_data[int(n * 0.999)]
    pmax = sorted_data[-1]
    return p50, p90, p99, p999, pmax

def build_dashboard():
    os.makedirs(REPORT_DIR, exist_ok=True)
    timestamps, base_lat, base_q, feat_lat, feat_q = synthesize_telemetry()
    
    base_p50, base_p90, base_p99, base_p999, base_max = calculate_percentiles(base_lat)
    feat_p50, feat_p90, feat_p99, feat_p999, feat_max = calculate_percentiles(feat_lat)
    
    print("Rendering Interactive Plotly Dashboard...")

    # Create 2x2 Subplot Grid
    fig = make_subplots(
        rows=2, cols=2,
        specs=[[{"secondary_y": True, "colspan": 2}, None],
               [{"type": "histogram"}, {"type": "bar"}]],
        subplot_titles=("Latency vs. Queue Depth (Time-Series)", "Latency Distribution (Bimodal Profiling)", "Tail Percentiles (p99.99)")
    )

    # ---------------------------------------------------------
    # 1. Dual-Axis Time-Series (Proving Little's Law)
    # ---------------------------------------------------------
    # Baseline
    fig.add_trace(go.Scatter(x=timestamps, y=base_lat, mode='lines', name='Baseline Latency (ns)', line=dict(color='rgba(0, 255, 0, 0.7)', width=1)), row=1, col=1, secondary_y=False)
    # Feature
    fig.add_trace(go.Scatter(x=timestamps, y=feat_lat, mode='lines', name='Feature Latency (ns)', line=dict(color='rgba(255, 0, 0, 0.7)', width=1)), row=1, col=1, secondary_y=False)
    # Feature Queue Depth
    fig.add_trace(go.Scatter(x=timestamps, y=feat_q, mode='lines', name='Feature Queue Depth', line=dict(color='rgba(100, 100, 255, 0.3)', dash='dot'), fill='tozeroy'), row=1, col=1, secondary_y=True)

    # ---------------------------------------------------------
    # 2. Histogram (Detecting Cache Misses)
    # ---------------------------------------------------------
    fig.add_trace(go.Histogram(x=base_lat, name='Baseline Distribution', opacity=0.75, marker_color='green'), row=2, col=1)
    fig.add_trace(go.Histogram(x=feat_lat, name='Feature Distribution', opacity=0.75, marker_color='red'), row=2, col=1)

    # ---------------------------------------------------------
    # 3. Percentile Tail Chart
    # ---------------------------------------------------------
    categories = ['p50', 'p90', 'p99', 'p99.9', 'MAX']
    fig.add_trace(go.Bar(x=categories, y=[base_p50, base_p90, base_p99, base_p999, base_max], name='Baseline Percentiles', marker_color='green'), row=2, col=2)
    fig.add_trace(go.Bar(x=categories, y=[feat_p50, feat_p90, feat_p99, feat_p999, feat_max], name='Feature Percentiles', marker_color='red'), row=2, col=2)

    # ---------------------------------------------------------
    # Styling & Layout
    # ---------------------------------------------------------
    fig.update_layout(
        title_text="Quantitative Research Platform: Interactive Latency Explorer",
        template="plotly_dark",
        barmode='overlay',
        hovermode="x unified",
        height=900,
        showlegend=True
    )
    
    # Axis labels
    fig.update_yaxes(title_text="Execution Latency (ns)", row=1, col=1, secondary_y=False)
    fig.update_yaxes(title_text="Queue Fill Depth", row=1, col=1, secondary_y=True)
    fig.update_yaxes(title_text="Order Count", row=2, col=1)
    fig.update_yaxes(title_text="Latency (ns)", row=2, col=2)

    # Export to standalone HTML
    fig.write_html(OUTPUT_FILE, include_plotlyjs="cdn")
    print(f"Successfully generated standalone HTML: {OUTPUT_FILE}")

if __name__ == "__main__":
    build_dashboard()
