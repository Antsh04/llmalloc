//
// Created by antsh04 on 6/24/26.
//

#ifndef LLMALLOC_PAGE_METADATA_FOOTER_H
#define LLMALLOC_PAGE_METADATA_FOOTER_H

#include <cstdint>

namespace mm_arena::core {
    struct Chunk;
}

struct alignas(64) page_metadata {
    void *page_base;
    std::uint16_t free_count;
    std::uint8_t log2_size;
    std::uint8_t register_status;
    std::uint8_t bin_index;
    // Keep hot scalars and bitmap words 0..5 within cache line 0 (bytes 0..63).
    std::uint64_t page_block_bitmap[8];
    mm_arena::core::Chunk *chunk;
    page_metadata *next;
    page_metadata *prev;
};

static_assert(sizeof(page_metadata) == 128, "page_metadata must be 128 bytes for Chunk layout");
static_assert(alignof(page_metadata) == 64, "page_metadata must be cache-line aligned");

#endif //LLMALLOC_PAGE_METADATA_FOOTER_H
