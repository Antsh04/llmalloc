//
// Created by antsh04 on 6/25/26.
//

#ifndef LLMALLOC_RUN_TIME_VARIABLE_H
#define LLMALLOC_RUN_TIME_VARIABLE_H

#include <core/mmap.h>
#include <cstddef>
#include <cstdint>

namespace run_time_variables {
    inline constexpr std::size_t page_size = 4096;
    inline constexpr std::uint8_t page_size_log2 = 12;
    inline constexpr std::uintptr_t mask = page_size - 1;
}

#endif //LLMALLOC_RUN_TIME_VARIABLE_H
