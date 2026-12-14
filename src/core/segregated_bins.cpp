//
// Created by antsh04 on 6/24/26.
//

#include "segregated_bins.h"
#include "arena.h"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <core/bin_control.h>
#include <core/radix_tree.h>

void *segregated_bin::allocate(std::size_t sz) {
    if (!ar) [[unlikely]] {
        return nullptr;
    }
    if (sz > max_small_size) [[unlikely]] {
        return ar->allocate_new_custom_chunk(sz);
    }

    if (sz < 8) {
        sz = 8;
    }
    const std::size_t rounded = std::bit_ceil(sz);
    const auto index = static_cast<uint8_t>(std::countr_zero(rounded) - 3);
    return bin[index].allocate_block();
}

void *segregated_bin::allocate_aligned(std::size_t alignment, std::size_t sz) {
    if (!ar || alignment == 0 || !std::has_single_bit(alignment)) [[unlikely]] {
        return nullptr;
    }
    if (alignment <= run_time_variables::page_size) {
        const std::size_t effective = std::max(sz, alignment);
        return allocate(effective);
    }
    const std::size_t effective = (sz == 0) ? 1 : sz;
    return ar->allocate_new_custom_chunk(effective, alignment);
}

int segregated_bin::deallocate(void *ptr) {
    if (ptr == nullptr) [[unlikely]] {
        return 0;
    }
    if (!ar) [[unlikely]] {
        return -1;
    }

    const std::uintptr_t entry = ar->get_radix_tree().lookup(ptr);
    if (entry == 0) [[unlikely]] {
        return -1;
    }

    if (mm_arena::core::RadixTree::is_custom(entry)) [[unlikely]] {
        auto *meta = mm_arena::core::RadixTree::decode<mm_arena::core::CustomChunkMeta>(entry);
        return ar->deallocate_custom_chunk(ptr, meta);
    }

    auto *footer = mm_arena::core::RadixTree::decode<page_metadata>(entry);
    const uint8_t index = footer->bin_index;
    if (index >= num_bins) [[unlikely]] {
        return -1;
    }
    return bin[index].deallocate_block(ptr, footer);
}

std::size_t segregated_bin::usable_size(const void *ptr) const noexcept {
    if (ptr == nullptr || ar == nullptr) {
        return 0;
    }
    const std::uintptr_t entry = ar->get_radix_tree().lookup(ptr);
    if (entry == 0) {
        return 0;
    }
    if (mm_arena::core::RadixTree::is_custom(entry)) {
        const auto *meta = mm_arena::core::RadixTree::decode<mm_arena::core::CustomChunkMeta>(entry);
        return (meta->user_ptr == ptr) ? meta->user_size : 0;
    }
    const auto *footer = mm_arena::core::RadixTree::decode<page_metadata>(entry);
    const std::size_t block_size = std::size_t{1} << footer->log2_size;
    const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(ptr);
    if ((addr & (block_size - 1)) != 0) {
        return 0;
    }
    const std::uintptr_t page_start = reinterpret_cast<std::uintptr_t>(footer->page_base);
    const std::size_t block_index = (addr - page_start) >> footer->log2_size;
    const std::uint64_t bit_mask = std::uint64_t{1} << (block_index & 63);
    if ((footer->page_block_bitmap[block_index >> 6] & bit_mask) == 0) {
        return 0;
    }
    return block_size;
}
