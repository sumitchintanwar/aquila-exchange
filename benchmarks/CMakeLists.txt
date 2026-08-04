# benchmarks/CMakeLists.txt

find_package(benchmark QUIET)

# Make the shared framework headers available to all benchmark targets
include_directories(${CMAKE_CURRENT_SOURCE_DIR})

if (benchmark_FOUND)
    set(MICRO_BENCHMARKS
        bench_allocator
        bench_branch
        bench_integrity
        bench_itch
        bench_numa
        bench_order_book
        bench_orderbook
        bench_ouch
        bench_prefetch
        bench_publisher
        bench_recovery
        bench_replay
        bench_risk
        bench_session
        bench_simd
        bench_snapshot
        bench_soupbintcp
        bench_spin
        bench_tlb
        bench_validator
        bench_wal
    )
    
    set(SOAK_BENCHMARKS
        bench_persistence
        bench_simulator
        bench_soak
        bench_workload
        bench_longduration
    )

    # ── Level 2 System Benchmarks (standalone, no Google Benchmark dep) ─────
    set(SYSTEM_BENCHMARKS
        bench_e2e_pipeline
        bench_order_mix
        bench_symbol_scaling
        bench_depth_scaling
        bench_wal_detailed
        bench_snapshot_detailed
        bench_recovery_detailed
        bench_network_proto
        bench_cache_behavior
        bench_thread_scaling
        bench_failure_recovery
        bench_differential
    )

    # ── Regression Runner (standalone) ──────────────────────────────────────
    set(REGRESSION_BENCHMARKS
        bench_regression_runner
    )

    foreach(BENCH_NAME IN LISTS MICRO_BENCHMARKS)
        add_executable(${BENCH_NAME} micro/${BENCH_NAME}.cpp)
        target_link_libraries(${BENCH_NAME} PRIVATE core_lib benchmark::benchmark)
    endforeach()
    
    foreach(BENCH_NAME IN LISTS SOAK_BENCHMARKS)
        add_executable(${BENCH_NAME} soak/${BENCH_NAME}.cpp)
        target_link_libraries(${BENCH_NAME} PRIVATE core_lib benchmark::benchmark)
    endforeach()

    foreach(BENCH_NAME IN LISTS SYSTEM_BENCHMARKS)
        add_executable(${BENCH_NAME} system/${BENCH_NAME}.cpp)
        target_link_libraries(${BENCH_NAME} PRIVATE core_lib)
    endforeach()

    foreach(BENCH_NAME IN LISTS REGRESSION_BENCHMARKS)
        add_executable(${BENCH_NAME} regression/${BENCH_NAME}.cpp)
        target_link_libraries(${BENCH_NAME} PRIVATE core_lib)
    endforeach()

else()
    message(STATUS "Google Benchmark not found. Compiling system/regression benchmarks only.")

    # ── System + Regression benchmarks compile without Google Benchmark ──────
    set(SYSTEM_BENCHMARKS
        bench_e2e_pipeline
        bench_order_mix
        bench_symbol_scaling
        bench_depth_scaling
        bench_wal_detailed
        bench_snapshot_detailed
        bench_recovery_detailed
        bench_network_proto
        bench_cache_behavior
        bench_thread_scaling
        bench_failure_recovery
        bench_differential
    )

    foreach(BENCH_NAME IN LISTS SYSTEM_BENCHMARKS)
        add_executable(${BENCH_NAME} system/${BENCH_NAME}.cpp)
        target_link_libraries(${BENCH_NAME} PRIVATE core_lib)
    endforeach()

    add_executable(bench_longduration soak/bench_longduration.cpp)
    target_link_libraries(bench_longduration PRIVATE core_lib)

    add_executable(bench_regression_runner regression/bench_regression_runner.cpp)
    target_link_libraries(bench_regression_runner PRIVATE core_lib)
endif()
