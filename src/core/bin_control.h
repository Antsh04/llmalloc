//
// Created by antsh04 on 6/24/26.
//

#ifndef LLMALLOC_BIN_CONTROL_H
#define LLMALLOC_BIN_CONTROL_H

#include <core/arena_page_request_return_struct.h>
#include <core/page_metadata_footer.h>
#include <cstdint>

namespace mm_arena::core {
    class arena_manager;
}

struct bin_metadata {
    mm_arena::core::arena_manager *arena = nullptr;
    page_metadata *active_page = nullptr;
    page_metadata *partial_filled_page = nullptr;
    page_metadata *full_page = nullptr;
    uint32_t last_page_allocation_count = 1;

    page_metadata prototype{};

    [[nodiscard]] void *allocate_block();

    [[nodiscard]] bool deallocate_helper(page_metadata &footer, void *ptr);

    [[nodiscard]] int deallocate_block(void *ptr, page_metadata *page);
};

#endif //LLMALLOC_BIN_CONTROL_H
