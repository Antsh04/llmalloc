//
// Created by antsh04 on 6/25/26.
//
#include "core/bin_control.h"
#include"core/run_time_variable.h"
#include<bit>
#include<core/arena.h>

void *bin_metadata::allocate_block() {
    page_metadata *page = active_page;

    // Slow path
    if (page->free_count == 0) [[unlikely]] {
        page_metadata *old = page;
        if (partial_filled_page) [[likely]] {
            old->next = partial_filled_page;
            partial_filled_page = partial_filled_page->next;

            if (partial_filled_page)
                partial_filled_page->prev = nullptr;

            old->next->next = nullptr;
        } else {
            arena_page_request_return pg = arena->allocate_pages(
                prototype, static_cast<uint8_t>(last_page_allocation_count << 1));
            if (!pg.active_page) [[unlikely]] {
                return nullptr;
            }

            old->next = pg.active_page;

            if (pg.partial_page) {
                pg.partial_end->next = partial_filled_page;

                if (partial_filled_page)
                    partial_filled_page->prev = pg.partial_end;

                partial_filled_page = pg.partial_page;
            }

            constexpr uint8_t MAX_BATCH = 64;

            if (last_page_allocation_count < MAX_BATCH)
                last_page_allocation_count <<= 1;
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

    const std::size_t page_size = page->page_size;
    const std::size_t log2_size = page->log2_size;

    const auto fre_reg = static_cast<std::uint8_t>(std::countr_zero(
        static_cast<std::uint64_t>(~page->register_status)));

    std::uint64_t &bitmap = page->page_block_bitmap[fre_reg];
    const std::uint8_t bit = static_cast<std::uint8_t>(std::countr_zero(~bitmap));

    bitmap |= (1ULL << bit);
    if (bitmap == UINT64_MAX)
        page->register_status |= static_cast<uint8_t>(1u << fre_reg);
    --page->free_count;

    std::byte *page_start = reinterpret_cast<std::byte *>(page) + sizeof(page_metadata) - page_size;
    const std::size_t absolute_index = (static_cast<std::size_t>(fre_reg) << 6) | bit;

    return reinterpret_cast<void *>(page_start + (absolute_index << log2_size));
}


inline void bin_metadata::deallocate_helper(page_metadata &footer, void *ptr) {
    footer.free_count++;

    std::uintptr_t page_start_addr = reinterpret_cast<std::uintptr_t>(ptr) & (~run_time_variables::mask);
    auto block_index = static_cast<std::uint16_t>(
        (reinterpret_cast<std::uintptr_t>(ptr) - page_start_addr) >> (footer.log2_size));

    std::uint64_t bitmap_block = block_index >> 6;
    std::uint64_t block_offset = block_index & 63;
    footer.page_block_bitmap[bitmap_block] &= ~(1ULL << block_offset);

    footer.register_status = static_cast<uint8_t>(footer.register_status & ~(1ULL << bitmap_block));
}


int bin_metadata::deallocate_block(void *ptr, page_metadata *page_footer) {
    auto &footer = *reinterpret_cast<page_metadata *>(page_footer);
    bool was_full = (footer.free_count == 0);
    bool is_active = (&footer == active_page);

    deallocate_helper(footer, ptr);

    //if deallocated block was in partial_filled page
    auto block_free_for_page_annihilation = static_cast<uint16_t>(
        (run_time_variables::page_size - run_time_variables::page_metadata_size) >> footer.log2_size);
    bool need_to_fallback_to_arena = footer.free_count == block_free_for_page_annihilation;
    if (!is_active && need_to_fallback_to_arena) [[likely]] {
        if (&footer == partial_filled_page) [[unlikely]] {
            partial_filled_page = footer.next;
        }

        if (&footer == full_page) [[unlikely]] {
            full_page = footer.next;
        }


        if (footer.next) [[likely]] {
            footer.next->prev = footer.prev;
        }
        if (footer.prev) [[likely]] {
            footer.prev->next = footer.next;
        }

        footer.prev = nullptr;
        footer.next = nullptr;

        int t = arena->deallocate(static_cast<void *>(page_footer));

        if (t) [[unlikely]] {
            return 1;
        }
        return 0;
    }

    if (&footer == active_page) [[unlikely]] {
        return 0;
    }
    //if current block was in a full page
    if (was_full) [[likely]] {
        //removing from full page list
        if (footer.next) [[likely]] {
            footer.next->prev = footer.prev;
        }

        //checking if this page is current full page head in bin control struct
        if (&footer == full_page) [[unlikely]] {
            full_page = footer.next;
        }

        //removing from full page list
        if (footer.prev) [[likely]] {
            footer.prev->next = footer.next;
        }

        footer.prev = nullptr;
        footer.next = partial_filled_page;

        if (partial_filled_page) {
            partial_filled_page->prev = &footer;
        }

        partial_filled_page = &footer;
    }

    return 0;
}
