# benchmarks/CMakeLists.txt

find_package(benchmark QUIET)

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
    )

    foreach(BENCH_NAME IN LISTS MICRO_BENCHMARKS)
        add_executable(${BENCH_NAME} micro/${BENCH_NAME}.cpp)
        target_link_libraries(${BENCH_NAME} PRIVATE core_lib benchmark::benchmark)
    endforeach()
    
    foreach(BENCH_NAME IN LISTS SOAK_BENCHMARKS)
        add_executable(${BENCH_NAME} soak/${BENCH_NAME}.cpp)
        target_link_libraries(${BENCH_NAME} PRIVATE core_lib benchmark::benchmark)
    endforeach()
else()
    message(STATUS "Google Benchmark not found. Skipping microbenchmarks compilation.")
endif()
