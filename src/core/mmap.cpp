//
// Created by antsh04 on 6/14/26.
//

#include "mmap.h"
#include <cstdint>
#include <sys/mman.h>
#include <new>
#include <unistd.h>
#include <sys/auxv.h>

namespace mm_arena::core {
    [[nodiscard]] constexpr std::size_t huge_page_size() {
        return 2 * 1024 * 1024;
    }

    [[nodiscard]] std::size_t page_size() {
        static const std::size_t base_size = ::getauxval(AT_PAGESZ);
        return base_size;
    }

    [[nodiscard]] inline std::size_t align_to_huge(std::size_t size) {
        constexpr std::size_t hp = huge_page_size();
        return (size + (hp - 1)) & ~(hp - 1);
    }

    [[nodiscard]] inline std::size_t align_to_base(std::size_t size) {
        std::size_t bp = page_size();
        return (size + (bp - 1)) & ~(bp - 1);
    }

    [[nodiscard]] std::pair<void *, bool> map_pages(const std::size_t size) {
        const std::size_t huge_size = align_to_huge(size);
        void *p = ::mmap(nullptr, huge_size, PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE | MAP_HUGETLB, -1, 0);
        bool huge_tlb_used = true;
        if (p == MAP_FAILED) {
            const std::size_t base_sz = align_to_base(size);
            p = ::mmap(nullptr, base_sz, PROT_READ | PROT_WRITE,MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
            huge_tlb_used = false;
        }

        if (p == MAP_FAILED) {
            throw std::bad_alloc();
        }
        return {p, huge_tlb_used};
    }

    int mun_pages(void *ptr, std::size_t size) {
        if ((reinterpret_cast<std::uintptr_t>(ptr) & (huge_page_size() - 1)) == 0) {
            return ::munmap(ptr, align_to_huge(size));
        }
        return ::munmap(ptr, align_to_base(size));
    }
}
