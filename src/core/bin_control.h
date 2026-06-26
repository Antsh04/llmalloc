//
// Created by antsh04 on 6/24/26.
//

#ifndef LLMALLOC_BIN_CONTROL_H
#define LLMALLOC_BIN_CONTROL_H
#include<core/page_metadata_footer.h>
#include<cstdint>
#include<bit>
#include<core/arena.h>
#include<core/arena_page_request_return_struct.h>
struct bin_metadata {

    mm_arena::core::arena_manager* arena;
    page_metadata* active_page;
    page_metadata* partial_filled_page;
    page_metadata* full_page;
    static page_metadata prototype;
    static uint8_t last_page_allocation_count;

    [[nodiscard]]void* allocate_block();
};
#endif //LLMALLOC_BIN_CONTROL_H
