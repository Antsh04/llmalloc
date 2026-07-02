//
// Created by antsh04 on 6/24/26.
//

#include "segregated_bins.h"
#include<cstdint>
#include<bit>
#include<algorithm>
#include<core/bin_control.h>

#include "arena.h"

namespace mm_arena::core {
    class arena_manager;
}

void *segregated_bin::allocate(std::size_t sz) {
    //perfecting the size;
    sz = std::bit_ceil(sz);

    uint8_t index = static_cast<uint8_t>(std::max(0, std::countr_zero(sz) - 3));
    bool index_is_uncertain = (index < 9);

    void *ptr = nullptr;
    if (index_is_uncertain) [[likely]] {
        ptr = bin[index].allocate_block();
    } else [[unlikely]] {
        ptr = ar->allocate_new_custom_chunk(sz);
    }
    return ptr;
}

int segregated_bin::deallocate(void *ptr) {
    if (ptr == nullptr) [[unlikely]] {
        return 0;
    }

    bool is_custom = false;
    if (!ar->is_inside_arena(ptr)) {
        std::uintptr_t page_start_addr = reinterpret_cast<std::uintptr_t>(ptr) & (~run_time_variables::mask);
        std::uintptr_t page_footer_addr = page_start_addr + run_time_variables::footer_offset_from_start;
        auto *footer = reinterpret_cast<page_metadata *>(page_footer_addr);

        if (footer->bin_index < 9 && footer->page_size == run_time_variables::page_size)[[likely]] {
            is_custom = false;
        } else [[unlikely]]{
            is_custom = true;
        }

        if (is_custom) {
            auto *custom_footer = reinterpret_cast<page_metadata *>(page_start_addr);
            std::size_t size = custom_footer->page_size;
            mm_arena::core::mun_pages(reinterpret_cast<void *>(page_start_addr), size, custom_footer->huge_tlb_used);
            return 0;
        }
    }

    std::uintptr_t page_start_addr = reinterpret_cast<std::uintptr_t>(ptr) & (~run_time_variables::mask);
    std::uintptr_t page_footer_addr = page_start_addr + run_time_variables::footer_offset_from_start;

    auto &footer = *reinterpret_cast<page_metadata *>(page_footer_addr);
    uint8_t index = footer.bin_index;
    int val = bin[index].deallocate_block(ptr, &footer);

    return val;
}
