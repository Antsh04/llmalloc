//
// Created by antsh04 on 6/24/26.
//

#ifndef LLMALLOC_SEGREGATED_BINS_H
#define LLMALLOC_SEGREGATED_BINS_H
#include<cstdint>
#include<core/bin_control.h>
#include<core/page_metadata_footer.h>
#include<core/run_time_variable.h>

namespace mm_arena::core {
    class arena_manager;
}


class segregated_bin {
private:
    mm_arena::core::arena_manager *ar;
    inline static constexpr std::size_t num_bins = 12;
    bin_metadata bin[num_bins];
    uint32_t bin_space[5];
    friend class mm_arena::core::arena_manager;

public:
    [[nodiscard]]
    void *allocate(std::size_t sz);

    [[nodiscard]]
    int deallocate(void *ptr);
};


#endif //LLMALLOC_SEGREGATED_BINS_H
