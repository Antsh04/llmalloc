#include <cerrno>
#include <core/arena.h>
#include <core/page_metadata_footer.h>
#include <core/radix_tree.h>
#include <core/run_time_variable.h>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <gtest/gtest.h>
#include <limits>
#include <sys/mman.h>
#include <unordered_set>
#include <vector>

using mm_arena::core::arena_manager;
using mm_arena::core::Chunk;
using mm_arena::core::CustomChunkMeta;
using mm_arena::core::RadixTree;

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

    std::size_t count_partial_chain(page_metadata *head, page_metadata *expected_end) {
        std::size_t count = 0;
        page_metadata *prev = nullptr;
        page_metadata *cur = head;
        while (cur) {
            EXPECT_EQ(cur->prev, prev);
            prev = cur;
            cur = cur->next;
            ++count;
        }
        EXPECT_EQ(prev, expected_end);
        return count;
    }

    bool is_page_mapped(void *addr) {
        unsigned char vec = 0;
        errno = 0;
        return ::mincore(addr, run_time_variables::page_size, &vec) == 0;
    }
} // namespace

TEST(ArenaTest, InitClaimsNineActivePagesWithValidBitmaps) {
    arena_manager arena;
    arena.arena_init();

    const page_metadata probe = make_prototype(11);
    page_metadata *p = arena.allocate_single_page(probe);
    ASSERT_NE(p, nullptr);

    Chunk *initial = p->chunk;
    ASSERT_NE(initial, nullptr);
    // 9 pages claimed by arena_init() + 1 by probe => 486 free out of 496.
    EXPECT_EQ(initial->hdr.free_pages, Chunk::kDataPages - 10);
    EXPECT_EQ(initial->hdr.page_bitmap[0], (1ULL << 10) - 1);
    // Bits 48..63 of word 7 remain permanently marked unavailable.
    EXPECT_EQ(initial->hdr.page_bitmap[7], ~((1ULL << 48) - 1));
    EXPECT_EQ(initial->hdr.l1_status, 0u);

    // Every initial bin active page (indices 0..8) must be registered in RadixTree.
    for (std::size_t idx = 0; idx < 9; ++idx) {
        const page_metadata *meta = &initial->metas[idx];
        EXPECT_EQ(meta->chunk, initial);
        EXPECT_EQ(meta->log2_size, static_cast<uint8_t>(idx + 3));
        EXPECT_EQ(meta->bin_index, static_cast<uint8_t>(idx));
        EXPECT_EQ(meta->free_count, static_cast<uint16_t>(run_time_variables::page_size >> (idx + 3)));

        const std::uintptr_t entry = arena.get_radix_tree().lookup(meta->page_base);
        ASSERT_NE(entry, 0u);
        EXPECT_FALSE(RadixTree::is_custom(entry));
        EXPECT_EQ(RadixTree::decode<page_metadata>(entry), meta);
    }

    EXPECT_EQ(arena.deallocate(p), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(p->page_base), 0u);
    EXPECT_EQ(initial->hdr.free_pages, Chunk::kDataPages - 9);
}

TEST(ArenaTest, ChunkExhaustionFullToAvailableAndWord7Boundary) {
    arena_manager arena;
    arena.arena_init();

    const page_metadata proto = make_prototype(11);
    constexpr std::size_t kRemainingInInitial = Chunk::kDataPages - 9; // 487

    std::vector<page_metadata *> initial_pages;
    initial_pages.reserve(kRemainingInInitial);
    std::unordered_set<void *> seen_bases;
    seen_bases.reserve(Chunk::kDataPages + 16);

    Chunk *initial = nullptr;
    for (std::size_t i = 0; i < kRemainingInInitial; ++i) {
        page_metadata *pm = arena.allocate_single_page(proto);
        ASSERT_NE(pm, nullptr) << "Failed at page " << i;
        if (!initial) {
            initial = pm->chunk;
        }
        ASSERT_EQ(pm->chunk, initial);

        const auto page_idx = static_cast<std::size_t>(pm - initial->metas);
        EXPECT_GE(page_idx, 9u);
        EXPECT_LT(page_idx, Chunk::kDataPages);

        auto *expected_base = reinterpret_cast<std::byte *>(initial) +
                              ((Chunk::kMetadataPages + page_idx) << run_time_variables::page_size_log2);
        EXPECT_EQ(pm->page_base, expected_base);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(pm->page_base) & run_time_variables::mask, 0u);
        EXPECT_TRUE(seen_bases.insert(pm->page_base).second);

        const std::uintptr_t entry = arena.get_radix_tree().lookup(pm->page_base);
        EXPECT_EQ(RadixTree::decode<page_metadata>(entry), pm);

        initial_pages.push_back(pm);
    }

    ASSERT_NE(initial, nullptr);
    EXPECT_EQ(initial->hdr.free_pages, 0u);
    EXPECT_EQ(initial->hdr.l1_status, UINT8_MAX);
    for (std::size_t w = 0; w < 8; ++w) {
        EXPECT_EQ(initial->hdr.page_bitmap[w], UINT64_MAX);
    }

    // Overflowing the full chunk must allocate a brand-new chunk.
    page_metadata *spill = arena.allocate_single_page(proto);
    ASSERT_NE(spill, nullptr);
    EXPECT_NE(spill->chunk, initial);
    EXPECT_EQ(spill->chunk->hdr.free_pages, Chunk::kDataPages - 1);

    // Freeing the last data page (index 495, word 7 bit 47) moves initial back to available_chunks_.
    page_metadata *last_page = initial_pages.back();
    ASSERT_EQ(static_cast<std::size_t>(last_page - initial->metas), Chunk::kDataPages - 1);
    void *last_base = last_page->page_base;

    ASSERT_EQ(arena.deallocate(last_page), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(last_base), 0u);
    EXPECT_EQ(initial->hdr.free_pages, 1u);
    EXPECT_EQ(initial->hdr.l1_status, static_cast<uint8_t>(UINT8_MAX & ~(1u << 7)));
    EXPECT_EQ(initial->hdr.page_bitmap[7], UINT64_MAX & ~(1ULL << 47));

    // Next allocation must reuse the reopened slot on initial chunk.
    page_metadata *reused = arena.allocate_single_page(proto);
    ASSERT_EQ(reused, last_page);
    EXPECT_EQ(reused->chunk, initial);
    EXPECT_EQ(reused->page_base, last_base);
    EXPECT_EQ(initial->hdr.free_pages, 0u);
    EXPECT_EQ(initial->hdr.l1_status, UINT8_MAX);
    EXPECT_EQ(RadixTree::decode<page_metadata>(arena.get_radix_tree().lookup(last_base)), reused);

    EXPECT_EQ(arena.deallocate(spill), 0);
    for (page_metadata *pm : initial_pages) {
        EXPECT_EQ(arena.deallocate(pm), 0);
    }
}

TEST(ArenaTest, OneChunkHysteresisReclaimsExtraEmptyChunk) {
    arena_manager arena;
    arena.arena_init();

    const page_metadata proto = make_prototype(11);
    constexpr std::size_t kFillInitial = Chunk::kDataPages - 9;

    std::vector<page_metadata *> initial_pages;
    initial_pages.reserve(kFillInitial);
    for (std::size_t i = 0; i < kFillInitial; ++i) {
        page_metadata *pm = arena.allocate_single_page(proto);
        ASSERT_NE(pm, nullptr);
        initial_pages.push_back(pm);
    }

    // Allocate two full extra chunks so both are distinct and completely full.
    std::vector<page_metadata *> chunk2_pages;
    chunk2_pages.reserve(Chunk::kDataPages);
    Chunk *chunk2 = nullptr;
    for (std::size_t i = 0; i < Chunk::kDataPages; ++i) {
        page_metadata *pm = arena.allocate_single_page(proto);
        ASSERT_NE(pm, nullptr);
        if (!chunk2) {
            chunk2 = pm->chunk;
        }
        ASSERT_EQ(pm->chunk, chunk2);
        chunk2_pages.push_back(pm);
    }

    std::vector<page_metadata *> chunk3_pages;
    chunk3_pages.reserve(Chunk::kDataPages);
    Chunk *chunk3 = nullptr;
    for (std::size_t i = 0; i < Chunk::kDataPages; ++i) {
        page_metadata *pm = arena.allocate_single_page(proto);
        ASSERT_NE(pm, nullptr);
        if (!chunk3) {
            chunk3 = pm->chunk;
        }
        ASSERT_EQ(pm->chunk, chunk3);
        chunk3_pages.push_back(pm);
    }

    ASSERT_NE(chunk2, chunk3);
    const bool check_mincore = !chunk2->hdr.huge_tlb_used && !chunk3->hdr.huge_tlb_used;

    // Draining chunk2 leaves empty_chunk_count_ == 1, so chunk2 stays mapped for hysteresis.
    for (page_metadata *pm : chunk2_pages) {
        ASSERT_EQ(arena.deallocate(pm), 0);
    }
    if (check_mincore) {
        EXPECT_TRUE(is_page_mapped(chunk2));
    }

    // Draining chunk3 pushes empty_chunk_count_ > 1, so chunk3 must be munmap'd back to the OS.
    void *chunk3_addr = chunk3;
    for (std::size_t i = 0; i + 1 < chunk3_pages.size(); ++i) {
        ASSERT_EQ(arena.deallocate(chunk3_pages[i]), 0);
    }
    ASSERT_EQ(arena.deallocate(chunk3_pages.back()), 0);
    const bool chunk3_still_mapped = check_mincore ? is_page_mapped(chunk3_addr) : false;
    if (check_mincore) {
        EXPECT_FALSE(chunk3_still_mapped);
        EXPECT_EQ(errno, ENOMEM);
        EXPECT_TRUE(is_page_mapped(chunk2));
    }

    // Next allocation reuses the retained empty chunk2 without mapping a new chunk.
    page_metadata *reused = arena.allocate_single_page(proto);
    ASSERT_NE(reused, nullptr);
    EXPECT_EQ(reused->chunk, chunk2);
    EXPECT_EQ(chunk2->hdr.free_pages, Chunk::kDataPages - 1);

    EXPECT_EQ(arena.deallocate(reused), 0);
    for (page_metadata *pm : initial_pages) {
        EXPECT_EQ(arena.deallocate(pm), 0);
    }
}

TEST(ArenaTest, AllocatePagesBatchingAndCrossChunkSplit) {
    arena_manager arena;
    arena.arena_init();
    const page_metadata proto = make_prototype(6);

    // n == 0 coerces to a single active page.
    arena_page_request_return r0 = arena.allocate_pages(proto, 0);
    ASSERT_NE(r0.active_page, nullptr);
    EXPECT_EQ(r0.partial_page, nullptr);
    EXPECT_EQ(r0.partial_end, nullptr);
    EXPECT_EQ(r0.active_page->prev, nullptr);
    EXPECT_EQ(r0.active_page->next, nullptr);

    // n == 1 returns only active_page.
    arena_page_request_return r1 = arena.allocate_pages(proto, 1);
    ASSERT_NE(r1.active_page, nullptr);
    EXPECT_EQ(r1.partial_page, nullptr);
    EXPECT_EQ(r1.partial_end, nullptr);

    // n == 2 returns active_page + 1-node partial list.
    arena_page_request_return r2 = arena.allocate_pages(proto, 2);
    ASSERT_NE(r2.active_page, nullptr);
    ASSERT_NE(r2.partial_page, nullptr);
    EXPECT_EQ(r2.partial_page, r2.partial_end);
    EXPECT_EQ(count_partial_chain(r2.partial_page, r2.partial_end), 1u);

    // Leave exactly 2 free pages in initial chunk (9 init + 4 already taken = 13 used).
    std::vector<page_metadata *> filler;
    constexpr std::size_t kLeaveTwo = Chunk::kDataPages - 13 - 2;
    filler.reserve(kLeaveTwo);
    for (std::size_t i = 0; i < kLeaveTwo; ++i) {
        page_metadata *pm = arena.allocate_single_page(proto);
        ASSERT_NE(pm, nullptr);
        filler.push_back(pm);
    }
    Chunk *initial = r0.active_page->chunk;
    ASSERT_EQ(initial->hdr.free_pages, 2u);

    // Request 5 pages across the chunk boundary (2 from initial, 3 from new chunk).
    arena_page_request_return cross = arena.allocate_pages(proto, 5);
    ASSERT_NE(cross.active_page, nullptr);
    ASSERT_NE(cross.partial_page, nullptr);
    EXPECT_EQ(count_partial_chain(cross.partial_page, cross.partial_end), 4u);
    EXPECT_EQ(initial->hdr.free_pages, 0u);

    std::size_t from_initial = (cross.active_page->chunk == initial) ? 1u : 0u;
    std::size_t from_new = 1u - from_initial;
    std::unordered_set<void *> bases;
    bases.insert(cross.active_page->page_base);
    for (page_metadata *cur = cross.partial_page; cur != nullptr; cur = cur->next) {
        EXPECT_TRUE(bases.insert(cur->page_base).second);
        if (cur->chunk == initial) {
            ++from_initial;
        } else {
            ++from_new;
        }
    }
    EXPECT_EQ(from_initial, 2u);
    EXPECT_EQ(from_new, 3u);

    // Release everything cleanly.
    EXPECT_EQ(arena.deallocate(cross.active_page), 0);
    for (page_metadata *cur = cross.partial_page; cur != nullptr;) {
        page_metadata *next = cur->next;
        EXPECT_EQ(arena.deallocate(cur), 0);
        cur = next;
    }
    for (page_metadata *pm : filler) {
        EXPECT_EQ(arena.deallocate(pm), 0);
    }
    EXPECT_EQ(arena.deallocate(r2.active_page), 0);
    EXPECT_EQ(arena.deallocate(r2.partial_page), 0);
    EXPECT_EQ(arena.deallocate(r1.active_page), 0);
    EXPECT_EQ(arena.deallocate(r0.active_page), 0);
}

TEST(ArenaTest, DeallocateRejectsNullAndOrphanMetadata) {
    arena_manager arena;
    arena.arena_init();

    EXPECT_EQ(arena.deallocate(nullptr), -1);

    page_metadata orphan{};
    orphan.chunk = nullptr;
    EXPECT_EQ(arena.deallocate(&orphan), -1);
}

TEST(ArenaTest, CustomChunkAlignmentValidationAndListUnlinking) {
    arena_manager arena;
    arena.arena_init();

    // Invalid alignments and overflow must return nullptr cleanly.
    EXPECT_EQ(arena.allocate_new_custom_chunk(4096, 0), nullptr);
    EXPECT_EQ(arena.allocate_new_custom_chunk(4096, 3), nullptr);
    EXPECT_EQ(arena.allocate_new_custom_chunk(4096, 6000), nullptr);
    EXPECT_EQ(arena.allocate_new_custom_chunk(4096, 12288), nullptr);
    constexpr std::size_t kHighBit = std::size_t{1} << (std::numeric_limits<std::size_t>::digits - 1);
    EXPECT_EQ(arena.allocate_new_custom_chunk(kHighBit, kHighBit), nullptr);
    EXPECT_EQ(arena.allocate_new_custom_chunk(std::numeric_limits<std::size_t>::max(), 4096), nullptr);

    // s == 0 maps 1 page; alignment < 4096 clamps to 4096.
    void *a = arena.allocate_new_custom_chunk(0, 16);
    ASSERT_NE(a, nullptr);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(a) % 4096u, 0u);
    std::memset(a, 0x11, 4096);
    const std::uintptr_t entry_a = arena.get_radix_tree().lookup(a);
    ASSERT_TRUE(RadixTree::is_custom(entry_a));
    auto *meta_a = RadixTree::decode<CustomChunkMeta>(entry_a);
    ASSERT_NE(meta_a, nullptr);
    EXPECT_EQ(meta_a->user_ptr, a);
    EXPECT_EQ(meta_a->user_size, 4096u);
    EXPECT_GE(meta_a->mapped_size, 4096u);

    // Over-aligned 64 KiB custom chunk.
    void *b = arena.allocate_new_custom_chunk(5000, 65536);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(b) % 65536u, 0u);
    std::memset(b, 0x22, 5000);
    auto *meta_b = RadixTree::decode<CustomChunkMeta>(arena.get_radix_tree().lookup(b));
    ASSERT_NE(meta_b, nullptr);
    EXPECT_EQ(meta_b->user_size, 5000u);

    // Exact 2 MiB custom chunk exercises the optional HugeTLB branch cleanly.
    constexpr std::size_t kTwoMiB = 2ULL * 1024ULL * 1024ULL;
    void *c = arena.allocate_new_custom_chunk(kTwoMiB, 4096);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(c) % 4096u, 0u);
    static_cast<std::byte *>(c)[0] = std::byte{0x33};
    static_cast<std::byte *>(c)[kTwoMiB - 1] = std::byte{0x44};
    auto *meta_c = RadixTree::decode<CustomChunkMeta>(arena.get_radix_tree().lookup(c));
    ASSERT_NE(meta_c, nullptr);

    // Reject null metadata and mismatched user pointers.
    EXPECT_EQ(arena.deallocate_custom_chunk(b, nullptr), -1);
    EXPECT_EQ(arena.deallocate_custom_chunk(static_cast<std::byte *>(b) + 64, meta_b), -1);
    EXPECT_EQ(arena.deallocate_custom_chunk(a, meta_b), -1);

    // custom_chunks_ list is c (head) <-> b (middle) <-> a (tail).
    // Free middle, then head, then tail to cover every unlink branch.
    EXPECT_EQ(arena.deallocate_custom_chunk(b, meta_b), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(b), 0u);

    EXPECT_EQ(arena.deallocate_custom_chunk(c, meta_c), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(c), 0u);

    EXPECT_EQ(arena.deallocate_custom_chunk(a, meta_a), 0);
    EXPECT_EQ(arena.get_radix_tree().lookup(a), 0u);
}

TEST(ArenaTest, ResetIdempotentAndDoubleInitDoesNotLeak) {
    arena_manager arena;
    // Reset on uninitialized instance is a safe no-op.
    arena.reset();
    arena.reset();

    arena.arena_init();
    const page_metadata proto = make_prototype(11);
    std::vector<page_metadata *> pages;
    pages.reserve(Chunk::kDataPages + 10);
    for (std::size_t i = 0; i < Chunk::kDataPages + 10; ++i) {
        page_metadata *pm = arena.allocate_single_page(proto);
        ASSERT_NE(pm, nullptr);
        pages.push_back(pm);
    }
    void *custom = arena.allocate_new_custom_chunk(16384, 8192);
    ASSERT_NE(custom, nullptr);
    std::memset(custom, 0x5A, 16384);

    // Calling arena_init() while live allocations exist must cleanly reset everything.
    arena.arena_init();
    EXPECT_EQ(arena.get_radix_tree().lookup(custom), 0u);
    void *small = arena.get_seg().allocate(64);
    ASSERT_NE(small, nullptr);
    EXPECT_EQ(arena.get_seg().deallocate(small), 0);

    arena.reset();
    arena.reset();
}
