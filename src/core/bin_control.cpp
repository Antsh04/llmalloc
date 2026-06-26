//
// Created by antsh04 on 6/25/26.
//
#include "core/bin_control.h"
void* bin_metadata::allocate_block() {

    page_metadata* page = active_page;

    // Slow path
    if (page->free_count == 0) [[unlikely]] {

        page_metadata* old = page;

        if (old->next == nullptr) {
            arena_page_request_return pg =(*arena).allocate_pages(prototype,last_page_allocation_count<<1);
            pg.list_end->next = partial_filled_page;

            if (partial_filled_page)
                partial_filled_page->prev = pg.list_end;
            partial_filled_page = pg.list_start->next;
            if (partial_filled_page) {
                partial_filled_page->prev = nullptr;
            }

            pg.list_start ->next =nullptr;
            old->next = pg.list_start;
            last_page_allocation_count<<=1;
        }

        page = old->next;
        active_page = page;
        page->prev = nullptr;

        old->next = full_page;
        old->prev = nullptr;

        if (full_page)
            full_page->prev = old;

        full_page = old;
    }

    const std::size_t page_size   = page->page_size;
    const std::size_t log2_size   = page->log2_size;
    const std::size_t block_count = page_size >> log2_size;


    const std::uint8_t fre_reg =std::countr_zero(static_cast<std::uint64_t>(~page->register_status));

    std::uint64_t& bitmap = page->page_block_bitmap[7 - fre_reg];
    const std::uint8_t bit =std::countr_zero(~bitmap);


    bitmap |= (1ULL << bit);
    if (bitmap == UINT64_MAX)
        page->register_status |= (1u << fre_reg);
    --page->free_count;


    std::byte* page_start =reinterpret_cast<std::byte*>(page)+ sizeof(page_metadata)- page_size;

    const std::size_t absolute_index = block_count - 1 - ((fre_reg << 6) | bit);

    return reinterpret_cast<void*>(page_start + (absolute_index << log2_size));
}
