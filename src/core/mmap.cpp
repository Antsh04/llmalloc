//
// Created by antsh04 on 6/14/26.
//

#include "mmap.h"
#include<cstddef>
#include<sys/mman.h>
#include<new>
#include <unistd.h>
namespace mm_arena::core {
    [[nodiscard]]std::size_t page_size() {
        static const auto cached_page_size = static_cast<std::size_t>(sysconf(_SC_PAGESIZE));
        return cached_page_size;
    }

    [[nodiscard]]std::size_t aligned_size(std::size_t size) {
        std::size_t pg=page_size();

        return (size + (pg-1)) & ~(pg-1);
    }

    [[nodiscard]] void* map_pages(const std::size_t size) {

        void* p= ::mmap(nullptr,aligned_size(size),PROT_READ | PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_POPULATE,-1,0);

        if (p==MAP_FAILED) {
            throw std::bad_alloc();
        }

        return p;
    }

    int mun_pages(void* ptr, std::size_t size) {
        return ::munmap(ptr,aligned_size(size));;
    }
}
