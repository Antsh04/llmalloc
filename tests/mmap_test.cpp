#include <gtest/gtest.h>
#include "core/mmap.h"

TEST(CoreMmapTest, MapsAndUnmapsSinglePage)g {
    constexpr size_t PAGE_SIZE = 4096;
    void* ptr = mm_arena::core::map_pages(PAGE_SIZE);

    EXPECT_NE(ptr, nullptr); // GTest assertion

    // Prove we can write to it without segfaulting
    *static_cast<char*>(ptr) = 'A';
    EXPECT_EQ(*static_cast<char*>(ptr), 'A');

    int result = mm_arena::core::mun_pages(ptr, PAGE_SIZE);
    EXPECT_EQ(result, 0);
}
