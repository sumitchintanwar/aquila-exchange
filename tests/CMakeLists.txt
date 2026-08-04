# tests/CMakeLists.txt

set(FUZZ_TESTS
    fuzz_framer
    fuzz_engine
)

set(UNIT_TESTS
    test_integrity
    test_itch
    test_order_book
    test_ouch
    test_properties
    test_recovery_client
    test_risk
    test_session
    test_sharding
    test_soupbintcp
    test_tcp_framer
    test_tcp_parser
    test_tcp_sender
    test_validator
    test_wal
)

set(INTEGRATION_TESTS
    test_core
    test_crash_recovery
    test_publisher
    test_replay
    test_snapshot
)

set(CHAOS_TESTS
    test_chaos_storage
    test_differential
    test_stress
)

foreach(TEST_NAME IN LISTS UNIT_TESTS)
    add_executable(${TEST_NAME} unit/${TEST_NAME}.cpp)
    target_link_libraries(${TEST_NAME} PRIVATE core_lib)
    add_test(NAME unit_${TEST_NAME} COMMAND ${TEST_NAME})
endforeach()

foreach(TEST_NAME IN LISTS INTEGRATION_TESTS)
    add_executable(${TEST_NAME} integration/${TEST_NAME}.cpp)
    target_link_libraries(${TEST_NAME} PRIVATE core_lib)
    add_test(NAME integration_${TEST_NAME} COMMAND ${TEST_NAME})
endforeach()

foreach(TEST_NAME IN LISTS CHAOS_TESTS)
    add_executable(${TEST_NAME} chaos/${TEST_NAME}.cpp)
    target_link_libraries(${TEST_NAME} PRIVATE core_lib)
    add_test(NAME chaos_${TEST_NAME} COMMAND ${TEST_NAME})
endforeach()

set(FUZZ_TESTS
    fuzz_framer
    fuzz_engine
)

if(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    foreach(TEST_NAME IN LISTS FUZZ_TESTS)
        add_executable(${TEST_NAME} support/${TEST_NAME}.cpp)
        target_include_directories(${TEST_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
        target_link_libraries(${TEST_NAME} PRIVATE core_lib)
        target_compile_options(${TEST_NAME} PRIVATE -fsanitize=fuzzer,address,undefined -fno-omit-frame-pointer)
        target_link_options(${TEST_NAME} PRIVATE -fsanitize=fuzzer,address,undefined)
        target_compile_definitions(${TEST_NAME} PRIVATE LIBFUZZER_ENABLED)
    endforeach()
else()
    foreach(TEST_NAME IN LISTS FUZZ_TESTS)
        add_executable(${TEST_NAME} support/${TEST_NAME}.cpp)
        target_include_directories(${TEST_NAME} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/support)
        target_link_libraries(${TEST_NAME} PRIVATE core_lib)
        add_test(NAME smoke_${TEST_NAME} COMMAND ${TEST_NAME})
    endforeach()
endif()
