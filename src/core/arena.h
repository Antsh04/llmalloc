//
// Created by antsh04 on 6/16/26.
//

#ifndef LLMALLOC_ARENA_H
#define LLMALLOC_ARENA_H

#include<cstddef>
#include<cstdint>
#include<core/arena_page_request_return_struct.h>
#include<core/segregated_bins.h>

namespace mm_arena::core {
    class arena_manager {
    private:
        segregated_bin seg;
        std::size_t size = 0;
        std::uintptr_t base_offset = 0;
        std::uintptr_t arena_end_ptr = 0;
        std::uint64_t page_bitmap[2048] = {0};
        std::uint64_t l1_bitmap[32] = {0};
        std::uint32_t l2_bitmap = 0;

        std::size_t page_size = mm_arena::core::page_size();
        bool mmap_huge_tlb_used = true;

    public:
        void arena_init(std::size_t sz);

        [[nodiscard]]
        segregated_bin &get_seg() { return seg; }

        [[nodiscard]]
        arena_page_request_return allocate_pages(const page_metadata &page, uint8_t n);

        [[nodiscard]]
        int deallocate(void *ptr);

        inline page_metadata *allocate_single_page(const page_metadata &prototype);

        [[nodiscard]]
        void *allocate_new_custom_chunk(std::size_t s);

        [[nodiscard]]
        bool is_inside_arena(void *ptr) const {
            return reinterpret_cast<std::uintptr_t>(ptr) >= base_offset &&
                   reinterpret_cast<std::uintptr_t>(ptr) < arena_end_ptr;
        }
    };
}

#endif //LLMALLOC_ARENA_H
