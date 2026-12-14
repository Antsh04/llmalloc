//
// Created by antsh04 on 6/14/26.
//

#include "mmap.h"
#include <cstdint>
#include <new>
#include <sys/mman.h>
#include <unistd.h>

namespace mm_arena::core {
    [[nodiscard]] std::size_t page_size() {
        static const std::size_t base_size = static_cast<std::size_t>(::sysconf(_SC_PAGE_SIZE));
        return base_size;
    }

    [[nodiscard]] std::pair<void *, bool> map_pages(const std::size_t size) {
        if (size == 0) {
            return {nullptr, false};
        }

        void *p = MAP_FAILED;
        bool huge_tlb_used = false;

        // Only try HugeTLB for exact multi-2MB spans so small requests never waste 2MB frames,
        // and omit MAP_POPULATE so pages fault lazily (required for NUMA first-touch).
        if (size >= huge_page_size && (size % huge_page_size) == 0) {
            const std::size_t huge_size = align_to_huge(size);
            if (huge_size != 0) {
                p = ::mmap(nullptr, huge_size, PROT_READ | PROT_WRITE,
                           MAP_PRIVATE | MAP_ANONYMOUS | MAP_HUGETLB, -1, 0);
                if (p != MAP_FAILED) {
                    huge_tlb_used = true;
                }
            }
        }

        if (p == MAP_FAILED) {
            const std::size_t base_sz = align_to_base(size);
            if (base_sz == 0) {
                throw std::bad_alloc();
            }
            p = ::mmap(nullptr, base_sz, PROT_READ | PROT_WRITE,
                       MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
            huge_tlb_used = false;
        }

        if (p == MAP_FAILED) {
            throw std::bad_alloc();
        }
        return {p, huge_tlb_used};
    }

    int mun_pages(void *ptr, std::size_t size, bool huge_tlb_used) {
        if (ptr == nullptr || size == 0) {
            return 0;
        }
        const std::size_t aligned = huge_tlb_used ? align_to_huge(size) : align_to_base(size);
        if (aligned == 0) {
            return -1;
        }
        return ::munmap(ptr, aligned);
    }
}
