//
// Created by antsh04 on 6/24/26.
//

#ifndef LLMALLOC_SEGREGATED_BINS_H
#define LLMALLOC_SEGREGATED_BINS_H
#include<cstdint>
#include<core/bin_control.h>
#include<core/arena.h>


namespace run_time_variables {
    static inline const std::size_t page_size=mm_arena::core::page_size();
    static inline const uint64_t mask= (page_size) -1;

};

class segregated_bin {

private:
    bin_metadata bin[7];
    uint64_t page_block_bitmap;




public:
    [[nodiscard]]
    void* allocate(std::size_t sz) ;

    [[nodiscard]]
    int deallocate(void* ptr);

};


#endif //LLMALLOC_SEGREGATED_BINS_H
