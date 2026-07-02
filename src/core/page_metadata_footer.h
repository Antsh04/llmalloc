//
// Created by antsh04 on 6/24/26.
//

#ifndef LLMALLOC_PAGE_METADATA_FOOTER_H
#define LLMALLOC_PAGE_METADATA_FOOTER_H
#include<cstdint>
#include<core/mmap.h>

struct alignas(64) page_metadata {
    std::uint64_t page_block_bitmap[8];
    uint8_t log2_size;
    uint16_t free_count;
    uint8_t register_status;
    uint8_t bin_index;
    bool huge_tlb_used;

    std::size_t page_size;
    page_metadata *next;
    page_metadata *prev;
};

#endif //LLMALLOC_PAGE_METADATA_FOOTER_H
