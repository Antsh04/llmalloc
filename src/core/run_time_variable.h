//
// Created by antsh04 on 6/25/26.
//

#ifndef LLMALLOC_RUN_TIME_VARIABLE_H
#define LLMALLOC_RUN_TIME_VARIABLE_H
#include<core/page_metadata_footer.h>
#include<cstdint>
#include<bit>
namespace run_time_variables {

    static inline const std::size_t page_size =   mm_arena::core::page_size();
    static inline const uint8_t page_size_log2 = static_cast<uint8_t>(std::countr_zero(page_size));
    static inline const uint64_t mask  =   ( page_size) -1;

    static inline const std::uintptr_t footer_offset_from_start  =   page_size-sizeof(page_metadata);

    static inline constexpr std::size_t page_metadata_size =sizeof(page_metadata);

    static inline const std::uintptr_t page_start_offset_from_footer = page_size - page_metadata_size;
};

#endif //LLMALLOC_RUN_TIME_VARIABLE_H
