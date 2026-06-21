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
        src/core/mmap.h
        src/core/arena.cpp
        src/core/arena.h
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
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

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
add_executable(main
        main.cpp
)

target_link_libraries(main
        PRIVATE
        llmalloc
        project_warnings
)
add_library(sanitizers INTERFACE)

target_compile_options(sanitizers INTERFACE
        -fsanitize=address
        -g
)

target_link_options(sanitizers INTERFACE
        -fsanitize=address
)
target_link_libraries(llmalloc PRIVATE sanitizers)
target_link_libraries(main PRIVATE sanitizers)
target_link_libraries(mmap_test PRIVATE sanitizers)
