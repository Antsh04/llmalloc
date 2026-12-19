#include <core/arena.h>
#include <core/bin_control.h>
#include <core/page_metadata_footer.h>
#include <core/radix_tree.h>
#include <core/run_time_variable.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>
#include <unordered_set>
#include <vector>

using mm_arena::core::arena_manager;

namespace {
    page_metadata make_prototype(uint8_t log2_size) {
        page_metadata proto{};
        proto.log2_size = log2_size;
        proto.bin_index = static_cast<uint8_t>(log2_size - 3);
        proto.free_count = static_cast<uint16_t>(run_time_variables::page_size >> log2_size);

        for (std::size_t j = 0; j < 8; ++j) {
            proto.page_block_bitmap[j] = UINT64_MAX;
        }

        const auto full_free_registers = static_cast<uint8_t>(proto.free_count >> 6);
        const auto remaining_free_bits = static_cast<uint8_t>(proto.free_count & 63);

        proto.register_status = UINT8_MAX;
        for (uint8_t j = 0; j < full_free_registers; ++j) {
            proto.page_block_bitmap[j] = 0;
            proto.register_status = static_cast<uint8_t>(proto.register_status & ~(1u << j));
        }
        if (remaining_free_bits != 0) {
            proto.page_block_bitmap[full_free_registers] = ~((1ULL << remaining_free_bits) - 1);
            proto.register_status =
                static_cast<uint8_t>(proto.register_status & ~(1u << full_free_registers));
        }
        return proto;
    }

    bin_metadata make_bin(arena_manager &arena, uint8_t log2_size) {
        bin_metadata bin{};
        bin.arena = &arena;
        bin.prototype = make_prototype(log2_size);
        bin.active_page = arena.allocate_single_page(bin.prototype);
        return bin;
    }

    std::size_t count_list(page_metadata *head) {
        std::size_t n = 0;
        page_metadata *prev = nullptr;
        for (page_metadata *cur = head; cur != nullptr; cur = cur->next) {
            EXPECT_EQ(cur->prev, prev);
            prev = cur;
            ++n;
        }
        return n;
    }
} // namespace

TEST(BinControlTest, UninitializedBinRejectsAllocAndDealloc) {
    bin_metadata uninit{};
    EXPECT_EQ(uninit.allocate_block(), nullptr);

    int dummy = 0;
    EXPECT_EQ(uninit.deallocate_block(&dummy, nullptr), -1);

    page_metadata pm = make_prototype(3);
    EXPECT_EQ(uninit.deallocate_block(&dummy, &pm), -1);
}

TEST(BinControlTest, RefillBatchRampCappedAtFour) {
    arena_manager arena;
    arena.arena_init();

    // 2048 B bin => 2 blocks per page, making refill transitions fast and deterministic.
    bin_metadata bin = make_bin(arena, 11);
    ASSERT_NE(bin.active_page, nullptr);
    page_metadata *p0 = bin.active_page;
    EXPECT_EQ(bin.last_page_allocation_count, 1u);

    void *b0 = bin.allocate_block();
    void *b1 = bin.allocate_block();
    ASSERT_NE(b0, nullptr);
    ASSERT_NE(b1, nullptr);
    EXPECT_EQ(p0->free_count, 0u);
    EXPECT_EQ(bin.full_page, nullptr);

    // 1st refill: batch ramps 1 -> 2 (1 active + 1 partial).
    void *b2 = bin.allocate_block();
    ASSERT_NE(b2, nullptr);
    EXPECT_EQ(bin.last_page_allocation_count, 2u);
    EXPECT_EQ(bin.full_page, p0);
    EXPECT_EQ(p0->prev, nullptr);
    EXPECT_EQ(p0->next, nullptr);
    EXPECT_NE(bin.active_page, p0);
    EXPECT_EQ(bin.active_page->prev, nullptr);
    EXPECT_EQ(bin.active_page->next, nullptr);
    EXPECT_EQ(count_list(bin.partial_filled_page), 1u);

    // Fill active_page, then consume the 1 partial page.
    ASSERT_NE(bin.allocate_block(), nullptr);
    page_metadata *p_from_partial = bin.partial_filled_page;
    ASSERT_NE(bin.allocate_block(), nullptr);
    EXPECT_EQ(bin.active_page, p_from_partial);
    EXPECT_EQ(bin.partial_filled_page, nullptr);
    EXPECT_EQ(count_list(bin.full_page), 2u);

    // Fill active_page to trigger 2nd refill: batch ramps 2 -> 4 (1 active + 3 partial).
    ASSERT_NE(bin.allocate_block(), nullptr);
    ASSERT_NE(bin.allocate_block(), nullptr);
    EXPECT_EQ(bin.last_page_allocation_count, 4u);
    EXPECT_EQ(count_list(bin.partial_filled_page), 3u);
    EXPECT_EQ(count_list(bin.full_page), 3u);

    // Consume active + all 3 partial pages (7 more blocks), then trigger 3rd refill.
    for (int i = 0; i < 7; ++i) {
        ASSERT_NE(bin.allocate_block(), nullptr);
    }
    EXPECT_EQ(bin.partial_filled_page, nullptr);
    ASSERT_NE(bin.allocate_block(), nullptr);
    // Must stay capped at MAX_BATCH == 4 (1 active + 3 partial).
    EXPECT_EQ(bin.last_page_allocation_count, 4u);
    EXPECT_EQ(count_list(bin.partial_filled_page), 3u);
}

TEST(BinControlTest, FullAndPartialListTransitionsAllPositions) {
    arena_manager arena;
    arena.arena_init();

    // 2048 B bin => 2 blocks/page.
    bin_metadata bin = make_bin(arena, 11);
    ASSERT_NE(bin.active_page, nullptr);

    struct BlockRef {
        void *ptr;
        page_metadata *page;
    };

    // Allocate 3 full pages (6 blocks) plus 1 block on a 4th active page.
    std::vector<BlockRef> blocks;
    for (int i = 0; i < 7; ++i) {
        void *p = bin.allocate_block();
        ASSERT_NE(p, nullptr);
        const std::uintptr_t entry = arena.get_radix_tree().lookup(p);
        ASSERT_NE(entry, 0u);
        blocks.push_back({p, mm_arena::core::RadixTree::decode<page_metadata>(entry)});
    }

    // Drain any pre-batched empty pages so partial_filled_page starts empty.
    ASSERT_EQ(count_list(bin.full_page), 3u);
    page_metadata *f_head = bin.full_page;
    page_metadata *f_mid = f_head->next;
    page_metadata *f_tail = f_mid->next;
    ASSERT_NE(f_head, nullptr);
    ASSERT_NE(f_mid, nullptr);
    ASSERT_NE(f_tail, nullptr);
    EXPECT_EQ(f_tail->next, nullptr);

    const std::size_t initial_partials = count_list(bin.partial_filled_page);

    auto find_blocks_for = [&](page_metadata *target) {
        std::vector<void *> out;
        for (const auto &b : blocks) {
            if (b.page == target) {
                out.push_back(b.ptr);
            }
        }
        return out;
    };

    auto mid_blks = find_blocks_for(f_mid);
    auto head_blks = find_blocks_for(f_head);
    auto tail_blks = find_blocks_for(f_tail);
    ASSERT_EQ(mid_blks.size(), 2u);
    ASSERT_EQ(head_blks.size(), 2u);
    ASSERT_EQ(tail_blks.size(), 2u);

    // Move full_page middle -> partial head.
    EXPECT_EQ(bin.deallocate_block(mid_blks[0], f_mid), 0);
    EXPECT_EQ(bin.full_page, f_head);
    EXPECT_EQ(f_head->next, f_tail);
    EXPECT_EQ(f_tail->prev, f_head);
    EXPECT_EQ(bin.partial_filled_page, f_mid);
    EXPECT_EQ(count_list(bin.partial_filled_page), initial_partials + 1);

    // Move full_page head -> partial head.
    EXPECT_EQ(bin.deallocate_block(head_blks[0], f_head), 0);
    EXPECT_EQ(bin.full_page, f_tail);
    EXPECT_EQ(f_tail->prev, nullptr);
    EXPECT_EQ(bin.partial_filled_page, f_head);
    EXPECT_EQ(f_head->next, f_mid);
    EXPECT_EQ(f_mid->prev, f_head);

    // Move full_page last node (tail) -> partial head.
    EXPECT_EQ(bin.deallocate_block(tail_blks[0], f_tail), 0);
    EXPECT_EQ(bin.full_page, nullptr);
    EXPECT_EQ(bin.partial_filled_page, f_tail);
    EXPECT_EQ(count_list(bin.partial_filled_page), initial_partials + 3);

    // Empty partial middle (f_head), head (f_tail), and remaining (f_mid) back to arena.
    void *base_head = f_head->page_base;
    void *base_mid = f_mid->page_base;
    void *base_tail = f_tail->page_base;

    EXPECT_EQ(bin.deallocate_block(head_blks[1], f_head), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(base_head), 0u);
    EXPECT_EQ(bin.partial_filled_page, f_tail);
    EXPECT_EQ(f_tail->next, f_mid);
    EXPECT_EQ(f_mid->prev, f_tail);

    EXPECT_EQ(bin.deallocate_block(tail_blks[1], f_tail), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(base_tail), 0u);
    EXPECT_EQ(bin.partial_filled_page, f_mid);
    EXPECT_EQ(f_mid->prev, nullptr);

    EXPECT_EQ(bin.deallocate_block(mid_blks[1], f_mid), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(base_mid), 0u);
    EXPECT_EQ(count_list(bin.partial_filled_page), initial_partials);
}

TEST(BinControlTest, ActivePageRetainedWhenEmptiedAndInvalidFreesRejected) {
    arena_manager arena;
    arena.arena_init();

    bin_metadata bin = make_bin(arena, 6); // 64 B blocks, 64/page
    page_metadata *active = bin.active_page;
    ASSERT_NE(active, nullptr);
    void *active_base = active->page_base;

    void *p = bin.allocate_block();
    ASSERT_NE(p, nullptr);
    EXPECT_EQ(active->free_count, 63u);

    // Unaligned interior pointer must fail without altering metadata.
    const std::uint8_t saved_reg = active->register_status;
    const std::uint64_t saved_bm = active->page_block_bitmap[0];
    EXPECT_FALSE(bin.deallocate_helper(*active, static_cast<std::byte *>(p) + 1));
    EXPECT_EQ(bin.deallocate_block(static_cast<std::byte *>(p) + 8, active), -1);
    EXPECT_EQ(active->free_count, 63u);
    EXPECT_EQ(active->register_status, saved_reg);
    EXPECT_EQ(active->page_block_bitmap[0], saved_bm);

    // Freeing the sole live block empties active_page, but it stays active and mapped.
    EXPECT_EQ(bin.deallocate_block(p, active), 0);
    EXPECT_EQ(active->free_count, 64u);
    EXPECT_EQ(bin.active_page, active);
    EXPECT_NE(arena.get_radix_tree().lookup(active_base), 0u);

    // Double-free is rejected without altering free_count or bitmap.
    EXPECT_FALSE(bin.deallocate_helper(*active, p));
    EXPECT_EQ(bin.deallocate_block(p, active), -1);
    EXPECT_EQ(active->free_count, 64u);
    EXPECT_EQ(active->page_block_bitmap[0], 0u);
}

TEST(BinControlTest, AllBinsExhaustAndReuseAcrossAllBitmapWords) {
    arena_manager arena;
    arena.arena_init();

    for (uint8_t log2_sz = 3; log2_sz <= 11; ++log2_sz) {
        const std::size_t block_size = std::size_t{1} << log2_sz;
        const std::size_t max_blocks = run_time_variables::page_size >> log2_sz;
        bin_metadata bin = make_bin(arena, log2_sz);
        page_metadata *page = bin.active_page;
        ASSERT_NE(page, nullptr);

        std::vector<void *> ptrs;
        ptrs.reserve(max_blocks);
        std::unordered_set<void *> unique;
        unique.reserve(max_blocks);

        for (std::size_t i = 0; i < max_blocks; ++i) {
            void *p = bin.allocate_block();
            ASSERT_NE(p, nullptr) << "log2=" << int(log2_sz) << " idx=" << i;
            EXPECT_EQ(reinterpret_cast<std::uintptr_t>(p) % block_size, 0u);
            EXPECT_GE(p, page->page_base);
            EXPECT_LT(static_cast<std::byte *>(p), static_cast<std::byte *>(page->page_base) + 4096);
            EXPECT_TRUE(unique.insert(p).second);
            std::memset(p, static_cast<int>(i & 0xFF), block_size);
            ptrs.push_back(p);
        }

        EXPECT_EQ(page->free_count, 0u);
        EXPECT_EQ(page->register_status, UINT8_MAX);
        for (std::size_t w = 0; w < 8; ++w) {
            EXPECT_EQ(page->page_block_bitmap[w], UINT64_MAX);
        }

        // Verify no block overwrote any neighbor across the entire page.
        for (std::size_t i = 0; i < max_blocks; ++i) {
            const auto *bytes = static_cast<const std::uint8_t *>(ptrs[i]);
            const auto expected = static_cast<std::uint8_t>(i & 0xFF);
            for (std::size_t b = 0; b < block_size; ++b) {
                ASSERT_EQ(bytes[b], expected) << "log2=" << int(log2_sz) << " idx=" << i;
            }
        }

        // For 8 B bin (512 blocks across words 0..7, spanning cache lines 0 and 1),
        // free and reallocate both ends of every 64-bit word.
        if (log2_sz == 3) {
            constexpr std::size_t kBoundaries[] = {
                0, 63, 64, 127, 128, 191, 192, 255, 256, 319, 320, 383, 384, 447, 448, 511};
            constexpr std::size_t kCount = sizeof(kBoundaries) / sizeof(kBoundaries[0]);
            for (std::size_t idx : kBoundaries) {
                ASSERT_EQ(bin.deallocate_block(ptrs[idx], page), 0);
            }
            EXPECT_EQ(page->free_count, static_cast<uint16_t>(kCount));
            EXPECT_EQ(page->register_status, 0u);

            std::unordered_set<void *> expected_reused;
            for (std::size_t idx : kBoundaries) {
                expected_reused.insert(ptrs[idx]);
            }
            for (std::size_t k = 0; k < kCount; ++k) {
                void *re = bin.allocate_block();
                ASSERT_NE(re, nullptr);
                EXPECT_EQ(expected_reused.erase(re), 1u);
            }
            EXPECT_TRUE(expected_reused.empty());
            EXPECT_EQ(page->free_count, 0u);
            EXPECT_EQ(page->register_status, UINT8_MAX);
        }

        // Free all blocks on the active page.
        for (std::size_t i = max_blocks; i > 0; --i) {
            EXPECT_EQ(bin.deallocate_block(ptrs[i - 1], page), 0);
        }
        EXPECT_EQ(page->free_count, max_blocks);
        EXPECT_EQ(bin.active_page, page);
    }
}
