//
// Created by antsh04 on 6/14/26.
//

#ifndef HEAPCRAFT_MMAP_H
#define HEAPCRAFT_MMAP_H

#include <cstddef>
#include <utility>

namespace mm_arena::core {
    constexpr std::size_t huge_page_size = 2 * 1024 * 1024;

    [[nodiscard]]
    std::size_t page_size();

    [[nodiscard]] inline std::size_t align_to_huge(std::size_t size) {
        constexpr std::size_t hp = huge_page_size;
        return (size + (hp - 1)) & ~(hp - 1);
    }

    [[nodiscard]] inline std::size_t align_to_base(std::size_t size) {
        std::size_t bp = page_size();
        return (size + (bp - 1)) & ~(bp - 1);
    }

    [[nodiscard]]
    std::pair<void *, bool> map_pages(std::size_t size);

    int mun_pages(void *ptr,
                  std::size_t size, bool huge_tlb_used);
}

#endif //HEAPCRAFT_MMAP_H
