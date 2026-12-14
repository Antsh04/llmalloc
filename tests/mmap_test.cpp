#include <gtest/gtest.h>
#include <limits>
#include "core/mmap.h"

TEST(CoreMmapTest, MapsAndUnmapsSinglePage) {
    constexpr size_t PAGE_SIZE = 4096;
    auto [ptr, huge_tlb_used] = mm_arena::core::map_pages(PAGE_SIZE);

    ASSERT_NE(ptr, nullptr);

    // Prove we can write to it without segfaulting
    *static_cast<char *>(ptr) = 'A';
    EXPECT_EQ(*static_cast<char *>(ptr), 'A');

    int result = mm_arena::core::mun_pages(ptr, PAGE_SIZE, huge_tlb_used);
    EXPECT_EQ(result, 0);
}

TEST(CoreMmapTest, AlignOverflowAndZeroSizeGuards) {
    EXPECT_EQ(mm_arena::core::align_to_base(std::numeric_limits<std::size_t>::max()), 0u);
    EXPECT_EQ(mm_arena::core::align_to_huge(std::numeric_limits<std::size_t>::max()), 0u);

    auto [zero_ptr, zero_huge] = mm_arena::core::map_pages(0);
    EXPECT_EQ(zero_ptr, nullptr);
    EXPECT_FALSE(zero_huge);

    EXPECT_EQ(mm_arena::core::mun_pages(nullptr, 4096, false), 0);
    EXPECT_EQ(mm_arena::core::mun_pages(reinterpret_cast<void *>(0x1000),
                                        std::numeric_limits<std::size_t>::max(), false),
              -1);
}
