cmake_minimum_required(VERSION 3.28.3)
project(llmalloc)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

option(LLMALLOC_ENABLE_SANITIZERS "Enable ASan and UBSan across library and tests" OFF)
option(LLMALLOC_ENABLE_LTO "Enable Link-Time Optimization (IPO) in Release builds" ON)
option(LLMALLOC_BUILD_TESTS "Build unit tests (fetches GoogleTest)" ON)
option(LLMALLOC_BUILD_BENCHMARKS "Build benchmarks (fetches Google Benchmark, jemalloc, tcmalloc)" ON)

# ============================================================================
# Compiler Warnings & Sanitizers
# ============================================================================
add_library(project_warnings INTERFACE)
target_compile_options(project_warnings INTERFACE
        $<$<OR:$<CXX_COMPILER_ID:GNU>,$<CXX_COMPILER_ID:Clang>>:
        -Wall
        -Wextra
        -Wpedantic
        -Werror
        -Wconversion
        -Wshadow
        >
)

add_library(sanitizers INTERFACE)
if(LLMALLOC_ENABLE_SANITIZERS)
    target_compile_options(sanitizers INTERFACE -fsanitize=address,undefined -fno-omit-frame-pointer -g)
    target_link_options(sanitizers INTERFACE -fsanitize=address,undefined)
endif()

# ============================================================================
# Core Library
# ============================================================================
add_library(llmalloc STATIC
        src/core/mmap.cpp
        src/core/mmap.h
        src/core/radix_tree.cpp
        src/core/radix_tree.h
        src/core/arena.cpp
        src/core/arena.h
        src/core/arena_page_request_return_struct.h
        src/core/bin_control.cpp
        src/core/bin_control.h
        src/core/page_metadata_footer.h
        src/core/run_time_variable.h
        src/core/segregated_bins.cpp
        src/core/segregated_bins.h
        src/core/llmalloc_api.cpp
)
target_include_directories(llmalloc
        PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${CMAKE_CURRENT_SOURCE_DIR}/src/include
)
target_link_libraries(llmalloc
        PRIVATE
        project_warnings
        PUBLIC
        sanitizers
)

set(LLMALLOC_IPO_ACTIVE OFF)
if(LLMALLOC_ENABLE_LTO AND NOT LLMALLOC_ENABLE_SANITIZERS AND CMAKE_BUILD_TYPE MATCHES "^(Release|RelWithDebInfo)$")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT ipo_supported OUTPUT ipo_error)
    if(ipo_supported)
        set_property(TARGET llmalloc PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
        set(LLMALLOC_IPO_ACTIVE ON)
    else()
        message(STATUS "IPO/LTO not supported: ${ipo_error}")
    endif()
endif()

# ============================================================================
# External Dependencies (Tests & Benchmarks)
# ============================================================================
if(LLMALLOC_BUILD_TESTS OR LLMALLOC_BUILD_BENCHMARKS)
    include(FetchContent)
endif()

if(LLMALLOC_BUILD_TESTS)
    FetchContent_Declare(
            googletest
            GIT_REPOSITORY https://github.com/google/googletest.git
            GIT_TAG v1.17.0
    )
    set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(googletest)

    enable_testing()
    include(GoogleTest)

    add_executable(mmap_test tests/mmap_test.cpp)
    target_link_libraries(mmap_test PRIVATE llmalloc project_warnings gtest_main)
    gtest_discover_tests(mmap_test)

    add_executable(radix_tree_test tests/radix_tree_test.cpp)
    target_link_libraries(radix_tree_test PRIVATE llmalloc project_warnings gtest_main)
    gtest_discover_tests(radix_tree_test)

    add_executable(arena_test tests/arena_test.cpp)
    target_link_libraries(arena_test PRIVATE llmalloc project_warnings gtest_main)
    gtest_discover_tests(arena_test)

    add_executable(bin_control_test tests/bin_control_test.cpp)
    target_link_libraries(bin_control_test PRIVATE llmalloc project_warnings gtest_main)
    gtest_discover_tests(bin_control_test)

    add_executable(segregated_bin_test tests/segregated_bin_test.cpp)
    target_link_libraries(segregated_bin_test PRIVATE llmalloc project_warnings gtest_main)
    gtest_discover_tests(segregated_bin_test)
endif()

if(LLMALLOC_BUILD_BENCHMARKS)
    FetchContent_Declare(
            google_benchmark
            GIT_REPOSITORY https://github.com/google/benchmark.git
            GIT_TAG v1.8.3
    )
    set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
    set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
    FetchContent_MakeAvailable(google_benchmark)

    include(ExternalProject)
    set(ext_install_dir "${CMAKE_BINARY_DIR}/external_deps")
    file(MAKE_DIRECTORY "${ext_install_dir}/include")

    ExternalProject_Add(
            jemalloc_ext
            URL https://github.com/jemalloc/jemalloc/releases/download/5.3.0/jemalloc-5.3.0.tar.bz2
            CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=${ext_install_dir} --with-jemalloc-prefix=je_
            BUILD_COMMAND make -j
            INSTALL_COMMAND make install
    )

    ExternalProject_Add(
            tcmalloc_ext
            URL https://github.com/gperftools/gperftools/releases/download/gperftools-2.15/gperftools-2.15.tar.gz
            CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=${ext_install_dir} --enable-minimal
            BUILD_COMMAND make -j
            INSTALL_COMMAND make install
    )

    add_library(ext_jemalloc STATIC IMPORTED GLOBAL)
    set_target_properties(ext_jemalloc PROPERTIES
            IMPORTED_LOCATION "${ext_install_dir}/lib/libjemalloc.a"
            INTERFACE_INCLUDE_DIRECTORIES "${ext_install_dir}/include"
    )
    add_dependencies(ext_jemalloc jemalloc_ext)

    add_library(ext_tcmalloc STATIC IMPORTED GLOBAL)
    set_target_properties(ext_tcmalloc PROPERTIES
            IMPORTED_LOCATION "${ext_install_dir}/lib/libtcmalloc_minimal.a"
            INTERFACE_INCLUDE_DIRECTORIES "${ext_install_dir}/include"
    )
    add_dependencies(ext_tcmalloc tcmalloc_ext)

    add_executable(seg_benchmark benchmarks/workloads/segregated_bin_bench.cpp)
    target_include_directories(seg_benchmark PRIVATE "${ext_install_dir}/include")
    target_link_libraries(seg_benchmark
            PRIVATE
            llmalloc
            project_warnings
            benchmark::benchmark
            ext_jemalloc
            ext_tcmalloc
    )
    target_compile_options(seg_benchmark PRIVATE -O3 -march=native -g -fno-omit-frame-pointer)
    target_link_options(seg_benchmark PRIVATE -g)
    if(LLMALLOC_IPO_ACTIVE)
        set_property(TARGET seg_benchmark PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
    endif()
endif()
