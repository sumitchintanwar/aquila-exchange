cmake_minimum_required(VERSION 3.20)
project(Aquila LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Aggressive optimizations for HFT
set(CMAKE_CXX_FLAGS_RELEASE "-O3 -march=native -mtune=native -DNDEBUG -flto -funroll-loops -fomit-frame-pointer -ffast-math -falign-functions=64 -falign-loops=64")
set(CMAKE_CXX_FLAGS_DEBUG "-O0 -g3 -fsanitize=address,undefined -fno-omit-frame-pointer")

# Disable ASan on Windows for MSVC
if (NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set(CMAKE_CXX_FLAGS_RELEASE "/O2 /Ob2 /Oi /Ot /Oy /GL /arch:AVX2")
    set(CMAKE_CXX_FLAGS_DEBUG "/Od /Zi")
endif()

# Core Header-Only Library Interface
add_library(core_lib INTERFACE)
target_include_directories(core_lib INTERFACE 
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

find_package(Threads REQUIRED)
target_link_libraries(core_lib INTERFACE Threads::Threads)

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    target_link_libraries(core_lib INTERFACE numa)
endif()

enable_testing()
add_subdirectory(tests)
add_subdirectory(benchmarks)