cmake_minimum_required(VERSION 3.28.3)
project(llmalloc)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ============================================================================
# Compiler Warnings Subsystem
# ============================================================================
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

add_library(sanitizers INTERFACE)
target_compile_options(sanitizers INTERFACE -fsanitize=address -g)
target_link_options(sanitizers INTERFACE -fsanitize=address)


add_library(llmalloc STATIC
        src/core/mmap.cpp
        src/core/mmap.h
        src/core/arena.cpp
        src/core/arena.h
        src/core/bin_control.cpp
        src/core/bin_control.h
        src/core/segregated_bins.cpp
        src/core/segregated_bins.h
)
target_include_directories(llmalloc
        PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src
        PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/allocator
)
target_link_libraries(llmalloc
        PRIVATE
        project_warnings
        sanitizers
)


include(FetchContent)
FetchContent_Declare(
        googletest
        GIT_REPOSITORY https://github.com/google/googletest.git
        GIT_TAG v1.17.0
)
include(ExternalProject)

# Shared local prefix for external builds inside the build directory
set(ext_install_dir "${CMAKE_BINARY_DIR}/external_deps")
file(MAKE_DIRECTORY "${ext_install_dir}/include")

# 1. compile jemalloc from release tarball (avoids autoconf dependency)
ExternalProject_Add(
        jemalloc_ext
        URL https://github.com/jemalloc/jemalloc/releases/download/5.3.0/jemalloc-5.3.0.tar.bz2
        CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=${ext_install_dir} --with-jemalloc-prefix=je_
        BUILD_COMMAND make -j
        INSTALL_COMMAND make install
)

# 2. compile tcmalloc (gperftools) from release tarball (minimal build for speed)
ExternalProject_Add(
        tcmalloc_ext
        URL https://github.com/gperftools/gperftools/releases/download/gperftools-2.15/gperftools-2.15.tar.gz
        CONFIGURE_COMMAND <SOURCE_DIR>/configure --prefix=${ext_install_dir} --enable-minimal
        BUILD_COMMAND make -j
        INSTALL_COMMAND make install
)

# Define imported library targets for clean linking semantics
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
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)


enable_testing()
include(GoogleTest)

#
#add_executable(mmap_test tests/mmap_test.cpp)
#target_link_libraries(mmap_test PRIVATE llmalloc project_warnings gtest_main sanitizers)
#gtest_discover_tests(mmap_test)

add_executable(segregated_bin_test tests/segregated_bin_test.cpp)
target_link_libraries(segregated_bin_test PRIVATE llmalloc project_warnings gtest_main sanitizers)
gtest_discover_tests(segregated_bin_test)
#
#add_executable(arena_test tests/arena_test.cpp)
#target_link_libraries(arena_test PRIVATE llmalloc project_warnings gtest_main sanitizers)
#gtest_discover_tests(arena_test)


#add_executable(main main.cpp)
#target_link_libraries(main PRIVATE llmalloc project_warnings sanitizers)

FetchContent_Declare(
        google_benchmark
        GIT_REPOSITORY https://github.com/google/benchmark.git
        GIT_TAG v1.8.3
)
set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(google_benchmark)
#
#
#add_executable(arena_benchmark benchmarks/workloads/arena_bench.cpp)
#
#target_include_directories(arena_benchmark PRIVATE "${ext_install_dir}/include")
#
#target_link_libraries(arena_benchmark
#        PRIVATE
#        llmalloc
#        project_warnings
#        benchmark::benchmark
#        ext_jemalloc
#        ext_tcmalloc
#        # sanitizers  <-- commented out to maintain performance tracking accuracy
#)

#target_compile_options(arena_benchmark PRIVATE -O3 -march=native)
