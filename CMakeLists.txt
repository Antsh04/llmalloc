cmake_minimum_required(VERSION 3.28.3)
project(llmalloc)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_library(project_warnings INTERFACE)
target_compile_options(project_warnings INTERFACE
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wshadow
        >
)

add_library(llmalloc STATIC
        src/core/mmap.cpp
)
target_include_directories(llmalloc
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/allocator
)
target_link_libraries(llmalloc PRIVATE project_warnings)

include(FetchContent)
FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

FetchContent_Declare(
        google_benchmark
        GIT_REPOSITORY https://github.com/google/benchmark.git
        GIT_TAG v1.9.1
)
set(BENCHMARK_DOWNLOAD_DEPENDENCIES OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_WERROR OFF CACHE BOOL "" FORCE)



FetchContent_MakeAvailable(googletest google_benchmark)

add_executable(mmap_test
        tests/mmap_test.cpp
)
target_link_libraries(mmap_test
        PRIVATE
        llmalloc
        project_warnings
        gtest_main
)

enable_testing()
include(GoogleTest)
gtest_discover_tests(mmap_test)

add_executable(mmap_bench
        benchmarks/workloads/mmap_bench.cpp
)
target_link_libraries(mmap_bench
        PRIVATE
        llmalloc
        benchmark::benchmark
)
