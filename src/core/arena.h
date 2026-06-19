//
// Created by antsh04 on 6/16/26.
//

#ifndef LLMALLOC_ARENA_H
#define LLMALLOC_ARENA_H

#include<cstddef>
#include<cstdint>

namespace  mm_arena::core {
    class arena_manager {
    private:
        std::size_t size;
        std::uintptr_t base_offset;
        std::uintptr_t offset;
        std::uintptr_t arena_end_ptr;
        struct block_header {
            std::size_t size;
        };

        struct freenode {
            freenode* next;
            freenode* prev;
        };

        freenode sentinel_head;
        freenode sentinel_tail;
        freenode* last_searched_node = sentinel_head.next;
        


    public:

        void arena_init(std::size_t sz) ;

        [[nodiscard]]
        std::uintptr_t allocate(std::size_t sz) ;

        [[nodiscard]]
        int deallocate(void* ptr) ;

    };
}

#endif //LLMALLOC_ARENA_H
