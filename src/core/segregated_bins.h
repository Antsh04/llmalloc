//
// Created by antsh04 on 6/24/26.
//

#ifndef LLMALLOC_SEGREGATED_BINS_H
#define LLMALLOC_SEGREGATED_BINS_H

#include <core/bin_control.h>
#include <core/page_metadata_footer.h>
#include <core/run_time_variable.h>
#include <cstddef>
#include <cstdint>

namespace mm_arena::core {
    class arena_manager;
}

class segregated_bin {
private:
    mm_arena::core::arena_manager *ar = nullptr;
    inline static constexpr std::size_t num_bins = 9;
    inline static constexpr std::size_t max_small_size = 2048;
    bin_metadata bin[num_bins]{};
    friend class mm_arena::core::arena_manager;

public:
    [[nodiscard]]
    void *allocate(std::size_t sz);

    [[nodiscard]]
    void *allocate_aligned(std::size_t alignment, std::size_t sz);

    [[nodiscard]]
    int deallocate(void *ptr);

    [[nodiscard]]
    std::size_t usable_size(const void *ptr) const noexcept;
};

#endif //LLMALLOC_SEGREGATED_BINS_H
