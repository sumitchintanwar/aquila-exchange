#include <benchmark/benchmark.h>
#include <hft/net/session_manager.hpp>

using namespace std;

using namespace hft::core::session;

static void BM_SessionManager_OrderRouting(benchmark::State& state) {
    SessionManager manager;
    manager.register_client(7, "JANE  ", "SECUREPASS");
    
    int socket_fd = 42;
    manager.on_login_request(socket_fd, 7, "JANE  ", "SECUREPASS", 1, 100);

    uint64_t tick = 1000;

    for (auto _ : state) {
        // Simulates the exact logic that happens every single time a TCP packet arrives.
        // Needs to map Socket(42) -> Client(7) -> Check LOGGED_IN state.
        bool allowed = manager.on_order_received(socket_fd, tick++);
        benchmark::DoNotOptimize(allowed);
    }
    
    state.SetItemsProcessed(state.iterations());
}

BENCHMARK(BM_SessionManager_OrderRouting);
BENCHMARK_MAIN();
