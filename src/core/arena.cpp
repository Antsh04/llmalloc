//
// Created by antsh04 on 6/16/26.
//

#include "arena.h"
#include<cstddef>
#include<cstdint>
#include<core/mmap.h>
#include<iostream>
#include<cassert>

namespace mm_arena::core {
    void arena_manager::arena_init(std::size_t sz) {
        base_offset = reinterpret_cast<std::uintptr_t>(mm_arena::core::map_pages(sz));
        offset = base_offset;
        size = sz;
        arena_end_ptr= base_offset+size;

        sentinel_head.next = &sentinel_tail;
        sentinel_head.prev=nullptr;
        sentinel_tail.prev = &sentinel_head;
        sentinel_tail.next = nullptr;
        last_searched_node = sentinel_head.next;
    }

    void* arena_manager::allocate(std::size_t sz) {
        if (sz<32 || sz> 2*1024*1024*100)
            return nullptr;
        const std::size_t alloc_size = (sz + 7) & ~7;

        // FIRST CHECKING FREELIST
        for(int i=0 ; i<10 ;i++){

            [[unlikely]]if (sentinel_head.next == &sentinel_tail && sentinel_tail.prev == &sentinel_head ) {
                break;
            }

            [[unlikely]]if(last_searched_node == &sentinel_tail) {
                last_searched_node=sentinel_head.next;
            }

            freenode *cur_node = last_searched_node;
            auto* header =reinterpret_cast<block_header*>(reinterpret_cast<std::size_t>(cur_node)- sizeof(block_header));

            // IF FOUND PERFECT FIT
            assert(cur_node != &sentinel_head && cur_node != &sentinel_tail && "Cursor poisoned by sentinels!");
            std::uintptr_t size_to_be_checked = (header->size & ~std::size_t(7));
            const bool is_perfect_fit_for_allocation = (size_to_be_checked >= alloc_size) && ((size_to_be_checked - alloc_size) < 32);
            if (is_perfect_fit_for_allocation) {
                auto cur_size =size_to_be_checked;
                header->size=header->size | 1;
                std::uintptr_t footer_addr = reinterpret_cast<std::uintptr_t>(cur_node) + cur_size;
                *reinterpret_cast<std::size_t*>(footer_addr) = cur_size;
                cur_node->prev->next= cur_node->next;
                cur_node->next->prev = cur_node->prev;
                last_searched_node= cur_node->next;
                if (last_searched_node == &sentinel_tail) {
                    last_searched_node = sentinel_head.next;
                }
                return reinterpret_cast<void*>(cur_node);
            }

            // FOUND GREATER BLOCK
            const bool is_greater_block_fit_for_alocation= (size_to_be_checked >= alloc_size) && ((size_to_be_checked - (alloc_size +sizeof(block_header) +sizeof(std::size_t))) >= 32);
            if (is_greater_block_fit_for_alocation) {

                const std::size_t original_flags = header->size & 7;
                const std::size_t pure_remaining_size = size_to_be_checked - (alloc_size + sizeof(block_header) + sizeof(std::size_t));
                header->size = pure_remaining_size | original_flags;

                auto* footer_cur_block = reinterpret_cast<uintptr_t*>(reinterpret_cast<std::uintptr_t>(header)+sizeof(block_header)+(header->size& ~std::size_t(7)));
                *footer_cur_block = pure_remaining_size;
                std::uintptr_t new_header_addr = reinterpret_cast<std::uintptr_t>(footer_cur_block) + sizeof(std::size_t);
                reinterpret_cast<block_header*>(new_header_addr) ->size= alloc_size | 1;
                *(reinterpret_cast<std::size_t*>((reinterpret_cast<std::byte*>(new_header_addr+ sizeof(block_header) + alloc_size))))= alloc_size;

                last_searched_node= cur_node->next;
                return reinterpret_cast<void*>(new_header_addr + sizeof(block_header));
            }

            last_searched_node= cur_node->next;

        }


        // CHECKING ARENA BASED FAST ALLOCATION
        const bool arena_has_enough_space = (offset+sizeof(block_header)+sizeof(std::size_t)+alloc_size)<= arena_end_ptr;
        if (arena_has_enough_space) {
            const std::uintptr_t block_start_addr = offset + sizeof(block_header);
            const std::uintptr_t block_end_addr = block_start_addr + alloc_size;

            reinterpret_cast<block_header *>(offset)->size = alloc_size | 1;
            *reinterpret_cast<std::size_t *>(block_end_addr) = alloc_size;
            offset = block_end_addr + sizeof(std::size_t);

            return reinterpret_cast<void*>(block_start_addr);
        }


        // WE NEED TO GET MORE SPACE FROM os
        std::size_t alloc_needed=alloc_size+ sizeof(block_header)+sizeof(std::size_t);
        const auto page_size = core::page_size();
        std::size_t block_tot_size = alloc_needed;
        alloc_needed= (alloc_needed+page_size-1) & ~(page_size -1);
        const auto new_base_offset = reinterpret_cast<std::uintptr_t>(map_pages(alloc_needed));
        const std::uintptr_t block_start_addr = new_base_offset + sizeof(block_header);
        (*reinterpret_cast<block_header*>(new_base_offset)).size = alloc_size| 3;
        *reinterpret_cast<std::uintptr_t*>(block_start_addr + alloc_size)= alloc_size;

        std::uintptr_t free_region_start_ptr = new_base_offset + block_tot_size;
        auto base_end_ptr= new_base_offset+alloc_needed;
        auto block_size = alloc_needed-block_tot_size;
        if (block_size<32) {
            core::mun_pages(reinterpret_cast<void*>(free_region_start_ptr) ,block_size);
            return reinterpret_cast<void*>(block_start_addr);
        }
        block_size-=sizeof(block_header)+sizeof(std::size_t);
        reinterpret_cast<block_header*>(free_region_start_ptr)->size=block_size|2;
        *reinterpret_cast<std::uintptr_t*>(base_end_ptr - sizeof(std::size_t))=block_size;

        auto freenode_start_addr= free_region_start_ptr + sizeof(block_header);
        auto *base_freenode = reinterpret_cast<freenode*>(freenode_start_addr);
        sentinel_tail.prev->next=base_freenode;
        base_freenode->prev=sentinel_tail.prev;
        sentinel_tail.prev=base_freenode;
        base_freenode->next = &sentinel_tail;
        return reinterpret_cast<void*>(block_start_addr);
    }

    int arena_manager::deallocate(void *ptr) {
        const std::uintptr_t block_head_addr = reinterpret_cast<std::uintptr_t>(ptr) - sizeof(block_header);
        auto *header = reinterpret_cast<block_header *>(block_head_addr);

        //dunamically allocated block deallocation
        const auto mun_map_needed = (header->size>>1) & 1;
        header->size = header->size & ~1;
        [[unlikely]]if (mun_map_needed) {
            auto base_ptr = reinterpret_cast<std::uintptr_t>(ptr) - sizeof(block_header);
            auto dealloc_needed= header->size + sizeof(block_header) + sizeof(std::size_t);
            mm_arena::core::mun_pages(reinterpret_cast<void*>(base_ptr) , dealloc_needed);
            return 0;
        }

        const bool if_prev = (block_head_addr > base_offset) && (block_head_addr<offset) ;
        const std::uintptr_t next_header_addr =reinterpret_cast<std::uintptr_t>(ptr) + (header->size & ~std::size_t(7)) + sizeof(std::size_t);
        const bool if_next = next_header_addr >= base_offset && (next_header_addr + sizeof(block_header)) <= offset;
        auto next_block_status=0;
        auto prev_block_status=0;

        // checking if prev block is free
        std::uintptr_t prev_footer_addr;
        std::size_t prev_size;
        block_header *prev_header ;
        [[likely]]if (if_prev) {
            prev_footer_addr = block_head_addr - sizeof(std::size_t);
            prev_size = *reinterpret_cast<std::size_t *>(prev_footer_addr) & ~(7);
            prev_header = reinterpret_cast<block_header *>(prev_footer_addr - prev_size - sizeof(block_header));
            prev_block_status = !(prev_header->size & 1);
        }

        //checking if next block is free;
        block_header *next_header ;
        freenode* next_freenode;
        [[likely]]if (if_next) {
            next_header = reinterpret_cast<block_header *>(next_header_addr);
            next_block_status = !(next_header->size & 1);
            next_freenode = reinterpret_cast<freenode *>(next_header_addr + sizeof(block_header));
        }

        // merge metadata collection
        const auto merge_constant = (next_block_status << 1) + prev_block_status;
        void *address = reinterpret_cast<char *>(block_head_addr) + sizeof(block_header);
        auto cur_freenode = static_cast<freenode*>(address);
        bool status_of_last_search ;
        bool last_search_status ;

        //doing merging;
        switch (merge_constant) {
            default:
                // just only adding single new block to freelist
                cur_freenode->next = &sentinel_tail;
                cur_freenode->prev = sentinel_tail.prev;

                sentinel_tail.prev->next = cur_freenode;
                sentinel_tail.prev = cur_freenode;
                last_search_status = last_searched_node==&sentinel_tail;
                if (last_search_status){
                    last_searched_node=cur_freenode;
                }
                break;

            case 1:
                // prev is free
                prev_header->size = prev_header->size + header->size + sizeof(std::size_t) + sizeof(block_header);
                *reinterpret_cast<std::uintptr_t *>(reinterpret_cast<std::uintptr_t>(ptr) + header->size) = prev_header->size;
                break;

            case 2:
                // next is free
                cur_freenode->next = next_freenode->next;
                cur_freenode->prev = next_freenode->prev;

                next_freenode->prev->next = cur_freenode;
                next_freenode->next->prev = cur_freenode;

                status_of_last_search =  last_searched_node == next_freenode;
                if (status_of_last_search)
                    last_searched_node=cur_freenode;

                header->size += next_header->size + sizeof(std::size_t) + sizeof(block_header);
                *reinterpret_cast<std::uintptr_t *>(next_header_addr + sizeof(block_header) + next_header->size) =
                        header->size;
                break;

            case 3:
                //both next and prev are free;
                next_freenode->next->prev= next_freenode->prev;
                next_freenode-> prev->next=next_freenode->next;
                status_of_last_search =  last_searched_node == next_freenode;
                if (status_of_last_search)
                    //since prev block is now big enough and is gauranteed to exist we shift last_searched_node to it
                    last_searched_node=reinterpret_cast<freenode*>(reinterpret_cast<std::byte*>(prev_header)+ sizeof(block_header));

                prev_header->size += header->size + next_header->size + 2 * (sizeof(std::size_t) + sizeof(block_header));
                *reinterpret_cast<std::uintptr_t *>(next_header_addr + sizeof(block_header) + next_header->size) =prev_header->size;
                break;
        }


        return 0;
    }

}
