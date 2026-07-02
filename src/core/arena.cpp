//
// Created by antsh04 on 6/16/26.

//

#include "arena.h"
#include<cstdint>
#include<core/mmap.h>
#include <bit>
#include<core/page_metadata_footer.h>
#include<cstring>
#include<core/run_time_variable.h>
#include<algorithm>

namespace mm_arena::core {
    void arena_manager::arena_init(const std::size_t sz) {
        std::pair<void *, bool> l = mm_arena::core::map_pages(sz);
        base_offset = reinterpret_cast<std::uintptr_t>(l.first);
        mmap_huge_tlb_used = l.second;
        size = mm_arena::core::align_to_base(sz);
        if (mmap_huge_tlb_used) [[likely]] {
            size = mm_arena::core::align_to_huge(sz);
        }

        arena_end_ptr = base_offset + size;
        std::memset(page_bitmap, 0, sizeof(page_bitmap));
        std::memset(l1_bitmap, 0, sizeof(l1_bitmap));
        l2_bitmap = 0;

        std::uintptr_t offset = base_offset;
        for (uint8_t i = 3; i <= 11; i++) {
            uint8_t index = i - 3;
            bin_metadata &cur_bin = this->seg.bin[index];
            seg.ar = this;

            cur_bin.arena = this;

            cur_bin.active_page = reinterpret_cast<page_metadata *>(
                offset + run_time_variables::footer_offset_from_start);
            offset += run_time_variables::page_size;
            page_metadata *footer = cur_bin.active_page;
            footer->prev = nullptr;
            footer->next = nullptr;
            footer->log2_size = i;
            footer->page_size = this->page_size;
            footer->bin_index = index;

            footer->free_count = static_cast<uint16_t>(
                (run_time_variables::page_size - run_time_variables::page_metadata_size) >> i);

            for (uint8_t j = 0; j < 8; ++j)
                footer->page_block_bitmap[j] = UINT64_MAX;

            uint8_t full_free_registers = footer->free_count >> 6;
            uint8_t remaining_free_bits = footer->free_count & 63;

            footer->register_status = UINT8_MAX;
            for (uint8_t j = 0; j < full_free_registers; ++j) {
                footer->page_block_bitmap[j] = 0;
                footer->register_status = static_cast<uint8_t>(footer->register_status & ~(1u << j));
            }

            if (remaining_free_bits) {
                footer->page_block_bitmap[full_free_registers] = ~((1ULL << remaining_free_bits) - 1);
                footer->register_status = static_cast<uint8_t>(footer->register_status & ~(1u << full_free_registers));
            }

            this->page_bitmap[0] |= (1ULL << index);
            cur_bin.prototype = *footer;
        }
    }

    inline page_metadata *arena_manager::allocate_single_page(const page_metadata &prototype) {
        if (l2_bitmap == UINT32_MAX) [[unlikely]] {
            std::pair<void *, bool> mapped = mm_arena::core::map_pages(page_size);
            auto *footer = reinterpret_cast<page_metadata *>(
                reinterpret_cast<std::byte *>(mapped.first) + (page_size - sizeof(page_metadata)));
            std::memcpy(footer, &prototype, sizeof(page_metadata));
            footer->page_size = page_size;
            footer->huge_tlb_used = mapped.second;
            return footer;
        }

        const std::uint8_t l2_idx = static_cast<std::uint8_t>(std::countr_zero(~l2_bitmap));
        std::uint64_t &l1 = l1_bitmap[l2_idx];
        const std::uint8_t l1_idx = static_cast<std::uint8_t>(std::countr_zero(~l1));

        const std::uint32_t page_bitmap_idx = (static_cast<std::uint32_t>(l2_idx) << 6) | l1_idx;
        std::uint64_t &bitmap = page_bitmap[page_bitmap_idx];
        const std::uint8_t bit_idx = static_cast<std::uint8_t>(std::countr_zero(~bitmap));

        bitmap |= (1ULL << bit_idx);
        if (bitmap == UINT64_MAX) [[unlikely]] {
            l1 |= (1ULL << l1_idx);

            if (l1 == UINT64_MAX) [[unlikely]] {
                l2_bitmap |= (1U << l2_idx);
            }
        }

        const std::uintptr_t page_index = (static_cast<std::uintptr_t>(page_bitmap_idx) << 6) | bit_idx;

        auto *footer = reinterpret_cast<page_metadata *>(
            reinterpret_cast<std::byte *>(base_offset) + (page_index << run_time_variables::page_size_log2) + (
                page_size - sizeof(page_metadata)));
        std::memcpy(footer, &prototype, sizeof(page_metadata));

        return footer;
    }

    arena_page_request_return arena_manager::allocate_pages(const page_metadata &prototype, uint8_t n) {
        arena_page_request_return ret{};

        ret.active_page = allocate_single_page(prototype);
        if (!ret.active_page) {
            return ret;
        }

        page_metadata *prev = ret.active_page;

        if (n > 1) {
            ret.partial_page = allocate_single_page(prototype);
            if (ret.partial_page) {
                prev->next = nullptr;
                ret.partial_page->prev = nullptr;
                prev = ret.partial_page;

                for (uint8_t i = 2; i < n; ++i) {
                    page_metadata *cur = allocate_single_page(prototype);
                    if (!cur) {
                        break;
                    }
                    prev->next = cur;
                    cur->prev = prev;
                    prev = cur;
                }

                ret.partial_end = prev;
                ret.partial_end->next = nullptr;
            }
        } else {
            ret.partial_page = nullptr;
            ret.partial_end = nullptr;
            ret.active_page->next = nullptr;
        }

        return ret;
    }

    int arena_manager::deallocate(void *ptr) {
        bool page_claim_back_by_arena = reinterpret_cast<std::uintptr_t>(ptr) >= base_offset && reinterpret_cast<
                                            std::uintptr_t>(ptr) < arena_end_ptr;
        if (page_claim_back_by_arena) [[likely]] {
            auto page_start_addr = reinterpret_cast<std::uintptr_t>(ptr) -
                                   run_time_variables::page_start_offset_from_footer;
            auto page_index_from_start = (page_start_addr - base_offset) >> run_time_variables::page_size_log2;

            auto page_block_index = (page_index_from_start) >> 6;
            auto page_block_offset = page_index_from_start & 63;

            page_bitmap[page_block_index] &= ~(1ULL << page_block_offset);

            auto l2_idx = page_block_index >> 6;
            auto l1_idx = page_block_index & 63;

            l1_bitmap[l2_idx] &= ~(1ULL << l1_idx);
            l2_bitmap &= ~(1U << l2_idx);
        } else [[unlikely]] {
            auto *footer = reinterpret_cast<page_metadata *>(ptr);
            std::size_t sz = footer->page_size;
            void *page_start = reinterpret_cast<void *>(
                reinterpret_cast<std::uintptr_t>(ptr) - (sz - sizeof(page_metadata)));
            mm_arena::core::mun_pages(page_start, sz, footer->huge_tlb_used);
        }
        return 0;
    }

    void *arena_manager::allocate_new_custom_chunk(std::size_t s) {
        std::size_t aligned_user_size = mm_arena::core::align_to_base(s);
        std::size_t total_mapped_size = aligned_user_size + page_size;

        try {
            std::pair<void *, bool> mapped = mm_arena::core::map_pages(total_mapped_size);

            auto *footer = reinterpret_cast<page_metadata *>(mapped.first);
            std::memset(footer, 0, sizeof(page_metadata));
            footer->bin_index = 255;
            footer->page_size = total_mapped_size;
            footer->huge_tlb_used = mapped.second;

            return reinterpret_cast<void *>(reinterpret_cast<std::byte *>(mapped.first) +
                                            run_time_variables::page_metadata_size);
        } catch (const std::bad_alloc &) {
            return nullptr;
        }
    }
}
