#include <benchmark/benchmark.h>

using namespace std;

// Custom entry point to allow global initialization if needed
int main(int argc, char** argv) {
    ::benchmark::Initialize(&argc, argv);
    
    // We can enforce global outputs here if arguments weren't provided.
    // However, Google Benchmark handles --benchmark_out=results.json natively.
    
    if (::benchmark::ReportUnrecognizedArguments(argc, argv)) {
        return 1;
    }
    
    ::benchmark::RunSpecifiedBenchmarks();
    ::benchmark::Shutdown();
    
    return 0;
}
