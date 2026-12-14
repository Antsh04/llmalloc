//
// Created by antsh04 on 6/25/26.
//

#include "core/bin_control.h"
#include "core/run_time_variable.h"
#include <bit>
#include <core/arena.h>

void *bin_metadata::allocate_block() {
    page_metadata *page = active_page;

    // Slow path: current active_page is exhausted or bin is uninitialized.
    if (!page || page->free_count == 0) [[unlikely]] {
        if (!arena) [[unlikely]] {
            return nullptr;
        }
        page_metadata *old = page;
        if (partial_filled_page) [[likely]] {
            page = partial_filled_page;
            partial_filled_page = partial_filled_page->next;
            if (partial_filled_page) {
                partial_filled_page->prev = nullptr;
            }
            page->next = nullptr;
            page->prev = nullptr;
        } else {
            // Keep refill batch small so transient bursts do not strand dozens of empty pages.
            constexpr uint8_t MAX_BATCH = 4;
            const uint8_t batch = (last_page_allocation_count < MAX_BATCH)
                                      ? static_cast<uint8_t>(last_page_allocation_count << 1)
                                      : MAX_BATCH;

            arena_page_request_return pg = arena->allocate_pages(prototype, batch);
            if (!pg.active_page) [[unlikely]] {
                return nullptr;
            }

            if (pg.partial_page) {
                pg.partial_end->next = partial_filled_page;
                if (partial_filled_page) {
                    partial_filled_page->prev = pg.partial_end;
                }
                partial_filled_page = pg.partial_page;
            }

            last_page_allocation_count = batch;
            page = pg.active_page;
            page->prev = nullptr;
            page->next = nullptr;
        }

        active_page = page;

        if (old) [[likely]] {
            old->next = full_page;
            old->prev = nullptr;
            if (full_page) {
                full_page->prev = old;
            }
            full_page = old;
        }
    }

    const std::size_t log2_size = page->log2_size;

    const auto fre_reg = static_cast<std::uint8_t>(
        std::countr_zero(static_cast<unsigned int>(static_cast<std::uint8_t>(~page->register_status))));

    std::uint64_t &bitmap = page->page_block_bitmap[fre_reg];
    const auto bit = static_cast<std::uint8_t>(std::countr_zero(~bitmap));

    bitmap |= (1ULL << bit);
    if (bitmap == UINT64_MAX) [[unlikely]] {
        page->register_status |= static_cast<uint8_t>(1u << fre_reg);
    }
    --page->free_count;

    auto *page_start = static_cast<std::byte *>(page->page_base);
    const std::size_t absolute_index = (static_cast<std::size_t>(fre_reg) << 6) | bit;

    return page_start + (absolute_index << log2_size);
}

bool bin_metadata::deallocate_helper(page_metadata &footer, void *ptr) {
    const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(ptr);
    const std::uintptr_t block_mask = (1ULL << footer.log2_size) - 1;
    if ((addr & block_mask) != 0) [[unlikely]] {
        return false; // Reject unaligned / interior pointers.
    }

    const std::uintptr_t page_start_addr = reinterpret_cast<std::uintptr_t>(footer.page_base);
    const auto block_index = static_cast<std::uint16_t>((addr - page_start_addr) >> footer.log2_size);

    const std::size_t bitmap_block = block_index >> 6;
    const std::size_t block_offset = block_index & 63;
    const std::uint64_t bit_mask = 1ULL << block_offset;

    if ((footer.page_block_bitmap[bitmap_block] & bit_mask) == 0) [[unlikely]] {
        return false; // Double-free detected.
    }

    footer.page_block_bitmap[bitmap_block] &= ~bit_mask;
    footer.register_status = static_cast<uint8_t>(footer.register_status & ~(1u << bitmap_block));
    ++footer.free_count;
    return true;
}

int bin_metadata::deallocate_block(void *ptr, page_metadata *page_footer) {
    if (!page_footer || !arena) [[unlikely]] {
        return -1;
    }

    auto &footer = *page_footer;
    const bool was_full = (footer.free_count == 0);
    const bool is_active = (&footer == active_page);

    if (!deallocate_helper(footer, ptr)) [[unlikely]] {
        return -1;
    }

    const auto max_blocks = static_cast<uint16_t>(run_time_variables::page_size >> footer.log2_size);
    const bool need_to_fallback_to_arena = (footer.free_count == max_blocks);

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

        return arena->deallocate(&footer);
    }

    if (is_active) [[unlikely]] {
        return 0;
    }

    if (was_full) [[likely]] {
        if (footer.next) [[likely]] {
            footer.next->prev = footer.prev;
        }
        if (&footer == full_page) [[unlikely]] {
            full_page = footer.next;
        }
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
