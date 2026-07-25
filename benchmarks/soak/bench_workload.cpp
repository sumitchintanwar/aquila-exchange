#include <benchmark/benchmark.h>
#include <hft/simulator/workload_generator.hpp>
#include <fstream>
#include <iostream>

using namespace std;

using namespace hft::core::workload;

static void BM_WorkloadGenerator_10Million(benchmark::State& state) {
    // Parse mock JSON config
    WorkloadConfig config = ConfigParser::parse_json("{ \"type\": \"burst\" }");
    WorkloadGenerator generator(config);

    size_t generated_count = 0;

    for (auto _ : state) {
        generator.generate();
        generated_count += generator.get_buffer().size();
    }
    
    state.counters["TotalOrders"] = generated_count;

    // Generate Workload Report for the final run
    auto counts = generator.get_symbol_distribution();
    ofstream report("e:\\Sumit Codes\\Season\\DE_SHAW\\High-Frequency-Trading-Exchange-Engine-main\\docs\\reports\\workload_report.md");
    if(report.is_open()) {
        report << "# Workload Generation Telemetry\n\n";
        report << "Successfully synthesized **" << config.num_orders << "** deterministic B-OUCH orders.\n\n";
        report << "## Zipf's Law Contention Distribution (Alpha = " << config.zipf_alpha << ")\n";
        report << "| Rank | Symbol | Order Volume | % of Traffic |\n";
        report << "|---|---|---|---|\n";
        for(size_t i = 0; i < 5; i++) { // Top 5 symbols
            double pct = (static_cast<double>(counts[i]) / config.num_orders) * 100.0;
            report << "| " << (i+1) << " | SYM" << i << " | " << counts[i] << " | " << pct << "% |\n";
        }
    }
}

BENCHMARK(BM_WorkloadGenerator_10Million);
BENCHMARK_MAIN();
