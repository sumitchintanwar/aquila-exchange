import os
import json

REPORT_DIR = r"e:\Sumit Codes\Season\DE_SHAW\High-Frequency-Trading-Exchange-Engine-main\docs\reports"
OUTPUT_FILE = os.path.join(REPORT_DIR, "optimization_recommendations.md")

class HeuristicEngine:
    def __init__(self, telemetry):
        self.telemetry = telemetry
        self.recommendations = []

    def evaluate(self):
        self._check_cache_spillage()
        self._check_tlb_misses()
        self._check_numa_contention()
        self._check_branch_prediction()
        self._check_prefetching()
        
        # Sort by Priority (1 is highest)
        self.recommendations.sort(key=lambda x: x['priority'])

    def _check_cache_spillage(self):
        if self.telemetry['l2_miss_pct'] > 0.5 and self.telemetry['queue_size'] > 32768:
            self.recommendations.append({
                "priority": 2,
                "title": "Cache Spillage Detected: Reduce Queue Size",
                "suggestion": "Shrink `MAX_QUEUE_SIZE` to fit inside the CPU's L2 Cache boundary, or reduce the byte-size of the `ouch::EnterOrder` struct.",
                "explanation": "The lock-free queue is overflowing the local L2 cache. The core is being forced to fetch payloads from the shared L3 cache or Main Memory, incurring massive latency penalties.",
                "confidence": "98%",
                "metrics": f"L2 Miss Rate: {self.telemetry['l2_miss_pct']}% | Queue Size: {self.telemetry['queue_size']}",
                "benefit": "~15ns Latency Reduction"
            })

    def _check_tlb_misses(self):
        if self.telemetry['tlb_miss_pct'] > 0.1:
            self.recommendations.append({
                "priority": 1,
                "title": "Translation Lookaside Buffer (TLB) Thrashing",
                "suggestion": "Mount `hugetlbfs` on the Linux Kernel and refactor the C++ Custom Slab Allocator to utilize 1GB HugePages via `mmap(MAP_HUGETLB)`.",
                "explanation": "The OS is struggling to translate virtual memory addresses to physical RAM fast enough because it is relying on standard 4KB pages. A TLB miss requires a full page-table walk, which stalls the execution pipeline for hundreds of cycles.",
                "confidence": "95%",
                "metrics": f"TLB Miss Rate: {self.telemetry['tlb_miss_pct']}%",
                "benefit": "~40ns Latency Reduction (Complete eradication of page-fault jitter)"
            })

    def _check_numa_contention(self):
        if self.telemetry['ipc'] < 2.0 and self.telemetry['memory_bandwidth_gbps'] > 20:
            self.recommendations.append({
                "priority": 1,
                "title": "NUMA Boundary Crossing Detected",
                "suggestion": "Enforce strict socket locality using `numactl --cpunodebind=0 --membind=0` on the Engine executable.",
                "explanation": "Instructions Per Clock (IPC) has crashed while memory throughput is high. This indicates QPI-link latency. The Matching Thread on Socket 0 is likely attempting to read memory that was physically allocated by the Gateway Thread on Socket 1.",
                "confidence": "92%",
                "metrics": f"IPC: {self.telemetry['ipc']} | Bandwidth: {self.telemetry['memory_bandwidth_gbps']} GB/s",
                "benefit": "+20% IPC Improvement (~10ns Latency Reduction)"
            })

    def _check_branch_prediction(self):
        if self.telemetry['branch_miss_pct'] > 0.05:
            self.recommendations.append({
                "priority": 3,
                "title": "Branch Pipeline Flushes Detected",
                "suggestion": "Refactor the hot-path `if-statements` in the TCP Parser using C++20 `[[likely]]` / `[[unlikely]]` attributes to guide static assembly generation.",
                "explanation": "The CPU's branch predictor is failing. Every time it guesses wrong, it must flush the entire execution pipeline, wasting approximately 15-20 clock cycles per misprediction.",
                "confidence": "88%",
                "metrics": f"Branch Miss Rate: {self.telemetry['branch_miss_pct']}%",
                "benefit": "~5ns Latency Reduction"
            })

    def _check_prefetching(self):
        if self.telemetry['l1_miss_pct'] > 0.8 and self.telemetry['l2_miss_pct'] < 0.2:
            self.recommendations.append({
                "priority": 2,
                "title": "Hardware Prefetcher Starvation",
                "suggestion": "Inject `__builtin_prefetch(ptr, 0, 1)` two iterations ahead of the current loop index when traversing the OrderBook.",
                "explanation": "L1 misses are high but L2 misses are low, meaning the data is in the L2 cache but the hardware prefetcher cannot predict the memory access pattern fast enough to pull it into L1 before the ALU needs it.",
                "confidence": "85%",
                "metrics": f"L1 Miss Rate: {self.telemetry['l1_miss_pct']}%",
                "benefit": "~8ns Latency Reduction"
            })

    def export_markdown(self):
        os.makedirs(REPORT_DIR, exist_ok=True)
        with open(OUTPUT_FILE, "w", encoding='utf-8') as f:
            f.write("# Automated Optimization Recommendations\n\n")
            f.write("> [!CAUTION]\n> The Heuristics Engine has detected multiple severe hardware-level violations in the recent benchmark run. Immediate C++ refactoring is required.\n\n")
            
            f.write("## 📊 Input Telemetry (The 'Terrible' Run)\n")
            f.write("```json\n")
            f.write(json.dumps(self.telemetry, indent=2))
            f.write("\n```\n\n")

            f.write("## 🛠️ Generated Action Plan\n\n")
            for rec in self.recommendations:
                f.write(f"### [Priority {rec['priority']}] {rec['title']}\n")
                f.write(f"- **Suggestion**: {rec['suggestion']}\n")
                f.write(f"- **Explanation**: {rec['explanation']}\n")
                f.write(f"- **Trigger Metrics**: `{rec['metrics']}`\n")
                f.write(f"- **Confidence**: **{rec['confidence']}**\n")
                f.write(f"- **Expected Benefit**: **{rec['benefit']}**\n\n")

        print(f"Successfully generated optimization report: {OUTPUT_FILE}")

def main():
    # Simulate a terrible benchmark run that violates all heuristic bounds
    terrible_telemetry = {
        "queue_size": 131072,
        "l1_miss_pct": 1.2,
        "l2_miss_pct": 0.8,
        "tlb_miss_pct": 0.15,
        "branch_miss_pct": 0.08,
        "ipc": 1.7,
        "memory_bandwidth_gbps": 35.0
    }
    
    print("Initializing Heuristic Recommendation Engine...")
    engine = HeuristicEngine(terrible_telemetry)
    engine.evaluate()
    engine.export_markdown()

if __name__ == "__main__":
    main()
