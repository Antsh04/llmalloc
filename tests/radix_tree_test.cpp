#include <core/page_metadata_footer.h>
#include <core/radix_tree.h>
#include <cstdint>
#include <gtest/gtest.h>

using mm_arena::core::RadixTree;

TEST(RadixTreeTest, HandlesNullHighBitsAndUnmapped) {
    RadixTree tree;
    EXPECT_EQ(tree.lookup(nullptr), 0u);

    const auto *unmapped = reinterpret_cast<const void *>(0x0000123456789000ULL);
    EXPECT_EQ(tree.lookup(unmapped), 0u);

    const auto *non_canonical = reinterpret_cast<const void *>(0x0001000000000000ULL);
    EXPECT_EQ(tree.lookup(non_canonical), 0u);
    EXPECT_FALSE(tree.set(non_canonical, 0x1000ULL));
}

TEST(RadixTreeTest, SetLookupClearTaggedEntries) {
    RadixTree tree;
    page_metadata pm{};
    std::uintptr_t fake_custom_storage = 0;

    const auto *page1 = reinterpret_cast<const void *>(0x0000001000001000ULL);
    const auto *page1_interior = reinterpret_cast<const void *>(0x0000001000001ABCULL);
    const auto *page2 = reinterpret_cast<const void *>(0x00007F0012345000ULL);

    ASSERT_TRUE(tree.set(page1, RadixTree::encode_page(&pm)));
    ASSERT_TRUE(tree.set(page2, RadixTree::encode_custom(&fake_custom_storage)));

    const std::uintptr_t v1 = tree.lookup(page1_interior);
    EXPECT_NE(v1, 0u);
    EXPECT_FALSE(RadixTree::is_custom(v1));
    EXPECT_EQ(RadixTree::decode<page_metadata>(v1), &pm);

    const std::uintptr_t v2 = tree.lookup(page2);
    EXPECT_NE(v2, 0u);
    EXPECT_TRUE(RadixTree::is_custom(v2));
    EXPECT_EQ(RadixTree::decode<std::uintptr_t>(v2), &fake_custom_storage);

    tree.clear(page1);
    EXPECT_EQ(tree.lookup(page1), 0u);
    EXPECT_NE(tree.lookup(page2), 0u);

    tree.clear(page2);
    EXPECT_EQ(tree.lookup(page2), 0u);
}

TEST(RadixTreeTest, OverwriteClearNoOpAndDestroyLifecycle) {
    RadixTree tree;
    page_metadata pm1{};
    page_metadata pm2{};
    std::uintptr_t custom_storage = 0;

    const auto *page = reinterpret_cast<const void *>(0x0000002000004000ULL);
    const auto *unmapped = reinterpret_cast<const void *>(0x0000002000008000ULL);
    const auto *non_canonical = reinterpret_cast<const void *>(0x0001000000000000ULL);

    // Clear on empty/unmapped/null/non-canonical must be safe no-ops.
    tree.clear(nullptr);
    tree.clear(non_canonical);
    tree.clear(unmapped);

    ASSERT_TRUE(tree.set(page, RadixTree::encode_page(&pm1)));
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(page)), &pm1);

    // Overwrite existing entry in-place.
    ASSERT_TRUE(tree.set(page, RadixTree::encode_page(&pm2)));
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(page)), &pm2);

    // Destroy clears all nodes and allows clean reuse afterward.
    tree.destroy();
    EXPECT_EQ(tree.lookup(page), 0u);

    ASSERT_TRUE(tree.set(page, RadixTree::encode_custom(&custom_storage)));
    const std::uintptr_t v = tree.lookup(page);
    EXPECT_TRUE(RadixTree::is_custom(v));
    EXPECT_EQ(RadixTree::decode<std::uintptr_t>(v), &custom_storage);
}

TEST(RadixTreeTest, BoundaryAndMultiSubtreeAddressing) {
    RadixTree tree;
    page_metadata pm_base{};
    page_metadata pm_adj{};
    page_metadata pm_l2{};
    page_metadata pm_l1{};
    page_metadata pm_top{};

    // Adjacent page (same L3), 16 MiB away (next L2), 64 GiB away (next L1), max 48-bit page.
    const auto *p_base = reinterpret_cast<const void *>(0x0000000000001000ULL);
    const auto *p_adj = reinterpret_cast<const void *>(0x0000000000002000ULL);
    const auto *p_l2 = reinterpret_cast<const void *>(0x0000000001001000ULL);
    const auto *p_l1 = reinterpret_cast<const void *>(0x0000001000001000ULL);
    const auto *p_top = reinterpret_cast<const void *>(0x0000FFFFFFFFF000ULL);
    const auto *p_non_canon = reinterpret_cast<const void *>(0x0001000000000000ULL);

    ASSERT_TRUE(tree.set(p_base, RadixTree::encode_page(&pm_base)));
    ASSERT_TRUE(tree.set(p_adj, RadixTree::encode_page(&pm_adj)));
    ASSERT_TRUE(tree.set(p_l2, RadixTree::encode_page(&pm_l2)));
    ASSERT_TRUE(tree.set(p_l1, RadixTree::encode_page(&pm_l1)));
    ASSERT_TRUE(tree.set(p_top, RadixTree::encode_page(&pm_top)));
    EXPECT_FALSE(tree.set(p_non_canon, RadixTree::encode_page(&pm_top)));

    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_base)), &pm_base);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_adj)), &pm_adj);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_l2)), &pm_l2);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_l1)), &pm_l1);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_top)), &pm_top);
    EXPECT_EQ(tree.lookup(reinterpret_cast<const void *>(0x0000FFFFFFFFFFFFULL)),
              RadixTree::encode_page(&pm_top));
    EXPECT_EQ(tree.lookup(p_non_canon), 0u);

    // Clearing one entry must not disturb adjacent or sibling-subtree entries.
    tree.clear(p_base);
    EXPECT_EQ(tree.lookup(p_base), 0u);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_adj)), &pm_adj);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_l2)), &pm_l2);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_l1)), &pm_l1);
    EXPECT_EQ(RadixTree::decode<page_metadata>(tree.lookup(p_top)), &pm_top);
}
