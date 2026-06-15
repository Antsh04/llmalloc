//
// Created by antsh04 on 6/14/26.
//

#ifndef HEAPCRAFT_MMAP_H
#define HEAPCRAFT_MMAP_H

#include <cstddef>

namespace mm_arena::core {

    [[nodiscard]]
    std::size_t page_size();

    [[nodiscard]]
    std::size_t aligned_size(std::size_t size);

    [[nodiscard]]
    void* map_pages(std::size_t size);

    int mun_pages(void* ptr,
                     std::size_t size);

}

#endif //HEAPCRAFT_MMAP_H
