//
// Created by antsh04 on 7/1/26.
//
#include <cerrno>
#include <core/arena.h>
#include <core/run_time_variable.h>
#include <cstring>
#include <gtest/gtest.h>
#include <limits>
#include <llmalloc/llmalloc.h>
#include <map>
#include <random>
#include <vector>

using mm_arena::core::arena_manager;

class SegregatedBintestSuite : public ::testing::Test {
protected:
    arena_manager arena;

public:
    void SetUp() override {
        arena.arena_init();
    }

    static bool is_aligned(const void *ptr, std::size_t alignment = 8) {
        return (reinterpret_cast<std::uintptr_t>(ptr) % alignment) == 0;
    }

    static void fill_pattern(void *ptr, std::size_t size, uint8_t payload) {
        std::memset(ptr, payload, size);
    }

    static bool verify_pattern(const void *ptr, std::size_t size, uint8_t payload) {
        const auto *bytes = static_cast<const uint8_t *>(ptr);
        for (std::size_t i = 0; i < size; i++) {
            if (bytes[i] != payload) {
                return false;
            }
        }
        return true;
    }
};

TEST_F(SegregatedBintestSuite, test_size_classes) {
    auto &seg = arena.get_seg();

    for (std::size_t sz = 8; sz <= 2048; sz <<= 1) {
        void *ptr1 = seg.allocate(sz);
        void *ptr2 = seg.allocate(sz - 1);
        void *ptr3 = seg.allocate(sz + 1);

        ASSERT_NE(ptr1, nullptr) << "Allocation failed for size " << sz;
        ASSERT_NE(ptr2, nullptr) << "Allocation failed for size " << (sz - 1);
        ASSERT_NE(ptr3, nullptr) << "Allocation failed for size " << (sz + 1);

        EXPECT_TRUE(is_aligned(ptr1, sz)) << "Block 1 not naturally aligned at size " << sz;
        EXPECT_TRUE(is_aligned(ptr2, sz >= 16 ? sz : 8)) << "Block 2 not aligned at size " << (sz - 1);
        EXPECT_TRUE(is_aligned(ptr3, sz < 2048 ? (sz << 1) : 4096));

        fill_pattern(ptr1, sz, 0xAA);
        fill_pattern(ptr2, sz - 1, 0xBB);
        fill_pattern(ptr3, sz + 1, 0xCC);

        EXPECT_TRUE(verify_pattern(ptr1, sz, 0xAA));
        EXPECT_TRUE(verify_pattern(ptr2, sz - 1, 0xBB));
        EXPECT_TRUE(verify_pattern(ptr3, sz + 1, 0xCC));

        EXPECT_EQ(seg.deallocate(ptr1), 0);
        EXPECT_EQ(seg.deallocate(ptr2), 0);
        EXPECT_EQ(seg.deallocate(ptr3), 0);
    }
}

TEST_F(SegregatedBintestSuite, test_page_annihilation) {
    auto &seg = arena.get_seg();
    const std::size_t block_size = 32;
    const std::size_t max_blocks = run_time_variables::page_size / block_size;
    std::vector<void *> all_ptrs;

    for (std::size_t i = 0; i < max_blocks * 2; ++i) {
        void *p = seg.allocate(block_size);
        ASSERT_NE(p, nullptr) << "Failed to allocate block at index " << i;
        all_ptrs.push_back(p);
    }

    std::map<std::uintptr_t, std::vector<void *>> page_buckets;
    const std::uintptr_t page_mask = ~(run_time_variables::page_size - 1);

    for (void *p : all_ptrs) {
        const std::uintptr_t page_base = reinterpret_cast<std::uintptr_t>(p) & page_mask;
        page_buckets[page_base].push_back(p);
    }

    ASSERT_EQ(page_buckets.size(), 2u);

    auto it = page_buckets.begin();
    auto &page1_blocks = it->second;
    ++it;
    auto &page2_blocks = it->second;

    for (void *p : page2_blocks) {
        EXPECT_EQ(seg.deallocate(p), 0);
    }
    for (std::size_t i = 0; i < page1_blocks.size() - 1; ++i) {
        EXPECT_EQ(seg.deallocate(page1_blocks[i]), 0);
    }
    EXPECT_EQ(seg.deallocate(page1_blocks.back()), 0);
}

TEST_F(SegregatedBintestSuite, test_list_transitions) {
    auto &seg = arena.get_seg();
    const std::size_t block_size = 128;
    const std::size_t blocks_per_page = run_time_variables::page_size / block_size;

    std::vector<void *> ptrs;
    for (std::size_t i = 0; i < blocks_per_page + 2; ++i) {
        void *p = seg.allocate(block_size);
        ASSERT_NE(p, nullptr);
        ptrs.push_back(p);
    }

    std::map<std::uintptr_t, std::vector<void *>> page_buckets;
    const std::uintptr_t page_mask = ~(run_time_variables::page_size - 1);
    for (void *p : ptrs) {
        const std::uintptr_t page_base = reinterpret_cast<std::uintptr_t>(p) & page_mask;
        page_buckets[page_base].push_back(p);
    }

    ASSERT_EQ(page_buckets.size(), 2u);

    auto it = page_buckets.begin();
    auto &first_page_blocks = it->second;
    ++it;
    auto &second_page_blocks = it->second;

    auto &full_page_blocks =
        (first_page_blocks.size() == blocks_per_page) ? first_page_blocks : second_page_blocks;
    auto &active_page_blocks =
        (first_page_blocks.size() == blocks_per_page) ? second_page_blocks : first_page_blocks;

    ASSERT_EQ(full_page_blocks.size(), blocks_per_page);

    EXPECT_EQ(seg.deallocate(full_page_blocks[0]), 0);
    for (std::size_t i = 1; i < full_page_blocks.size(); ++i) {
        EXPECT_EQ(seg.deallocate(full_page_blocks[i]), 0);
    }
    for (void *p : active_page_blocks) {
        EXPECT_EQ(seg.deallocate(p), 0);
    }
}

TEST_F(SegregatedBintestSuite, test_custom_chunks_full_payload_and_trap) {
    auto &seg = arena.get_seg();
    const std::vector<std::size_t> custom_sizes = {2049, 4096, 8192, 1024 * 1024, 10 * 1024 * 1024};

    for (std::size_t sz : custom_sizes) {
        void *ptr = seg.allocate(sz);
        ASSERT_NE(ptr, nullptr) << "Custom chunk allocation failed for size: " << sz;
        EXPECT_TRUE(is_aligned(ptr, 4096));

        fill_pattern(ptr, sz, 0x5A);

        // Explicitly plant a spoofed page_metadata inside user payload at +3968
        // (regression test for the old footer-probing type-confusion bug).
        if (sz >= 4096) {
            page_metadata fake{};
            fake.bin_index = 0;
            std::memcpy(static_cast<std::byte *>(ptr) + 4096 - sizeof(page_metadata), &fake, sizeof(fake));
        }

        EXPECT_EQ(seg.usable_size(ptr), sz);
        EXPECT_EQ(seg.deallocate(ptr), 0) << "Custom chunk deallocation failed for size: " << sz;
    }
}

TEST_F(SegregatedBintestSuite, test_edge_cases_and_safety) {
    auto &seg = arena.get_seg();

    // nullptr free is a safe no-op.
    EXPECT_EQ(seg.deallocate(nullptr), 0);

    // Zero-size returns valid 8-byte block.
    void *z = seg.allocate(0);
    ASSERT_NE(z, nullptr);
    EXPECT_EQ(seg.usable_size(z), 8u);
    EXPECT_EQ(seg.deallocate(z), 0);

    // Double-free is rejected cleanly without corrupting state.
    EXPECT_NE(seg.deallocate(z), 0);

    // Huge overflow size returns nullptr instead of triggering bit_ceil UB.
    EXPECT_EQ(seg.allocate(std::numeric_limits<std::size_t>::max()), nullptr);
    EXPECT_EQ(seg.allocate((std::size_t{1} << 63) + 1), nullptr);

    // Interior pointers (small & custom) and foreign pointers are rejected.
    void *small = seg.allocate(64);
    ASSERT_NE(small, nullptr);
    EXPECT_NE(seg.deallocate(static_cast<std::byte *>(small) + 8), 0);
    EXPECT_EQ(seg.usable_size(static_cast<std::byte *>(small) + 8), 0u);
    EXPECT_EQ(seg.deallocate(small), 0);

    void *custom = seg.allocate(16384);
    ASSERT_NE(custom, nullptr);
    // Page 0 interior pointer
    EXPECT_NE(seg.deallocate(static_cast<std::byte *>(custom) + 64), 0);
    EXPECT_EQ(seg.usable_size(static_cast<std::byte *>(custom) + 64), 0u);
    // Multi-page custom chunk interior pointers (pages >= 1 and last byte)
    EXPECT_NE(seg.deallocate(static_cast<std::byte *>(custom) + 4096), 0);
    EXPECT_EQ(seg.usable_size(static_cast<std::byte *>(custom) + 4096), 0u);
    EXPECT_NE(seg.deallocate(static_cast<std::byte *>(custom) + 8192), 0);
    EXPECT_EQ(seg.usable_size(static_cast<std::byte *>(custom) + 8192), 0u);
    EXPECT_NE(seg.deallocate(static_cast<std::byte *>(custom) + 16383), 0);
    EXPECT_EQ(seg.usable_size(static_cast<std::byte *>(custom) + 16383), 0u);
    EXPECT_EQ(seg.deallocate(custom), 0);

    int stack_var = 42;
    EXPECT_NE(seg.deallocate(&stack_var), 0);
    EXPECT_EQ(seg.usable_size(&stack_var), 0u);
}

TEST(ArenaLifecycleTest, UninitializedGuardsAndResetReinit) {
    arena_manager fresh;
    auto &uninit_seg = fresh.get_seg();
    int stack_var = 7;

    EXPECT_EQ(uninit_seg.allocate(64), nullptr);
    EXPECT_EQ(uninit_seg.allocate(4096), nullptr);
    EXPECT_EQ(uninit_seg.allocate_aligned(64, 64), nullptr);
    EXPECT_NE(uninit_seg.deallocate(&stack_var), 0);
    EXPECT_EQ(uninit_seg.usable_size(&stack_var), 0u);

    fresh.arena_init();
    void *s = uninit_seg.allocate(128);
    void *c = uninit_seg.allocate(16384);
    ASSERT_NE(s, nullptr);
    ASSERT_NE(c, nullptr);
    std::memset(s, 0x33, 128);
    std::memset(c, 0x44, 16384);

    fresh.reset();
    EXPECT_EQ(uninit_seg.allocate(64), nullptr);

    fresh.arena_init();
    void *s2 = uninit_seg.allocate(128);
    void *c2 = uninit_seg.allocate(8192);
    ASSERT_NE(s2, nullptr);
    ASSERT_NE(c2, nullptr);
    EXPECT_EQ(uninit_seg.deallocate(s2), 0);
    EXPECT_EQ(uninit_seg.deallocate(c2), 0);
}

TEST_F(SegregatedBintestSuite, test_scale_beyond_512mb) {
    auto &seg = arena.get_seg();

    // Allocate ~600 MiB via 2048B blocks (>307,200 blocks, >600 dynamic 2 MiB chunks)
    // proving the 512 MiB cap is completely removed and chunks reclaim cleanly.
    constexpr std::size_t kBlockSize = 2048;
    constexpr std::size_t kTargetBytes = 600ULL * 1024ULL * 1024ULL;
    constexpr std::size_t kCount = kTargetBytes / kBlockSize;

    std::vector<void *> ptrs;
    ptrs.reserve(kCount);

    for (std::size_t i = 0; i < kCount; ++i) {
        void *p = seg.allocate(kBlockSize);
        ASSERT_NE(p, nullptr) << "Failed past 512 MiB at block " << i;
        // Touch first/last byte so page faults happen without filling 600MB sequentially.
        auto *bytes = static_cast<std::uint8_t *>(p);
        bytes[0] = static_cast<std::uint8_t>(i & 0xFF);
        bytes[kBlockSize - 1] = static_cast<std::uint8_t>((i >> 8) & 0xFF);
        ptrs.push_back(p);
    }

    for (std::size_t i = 0; i < kCount; ++i) {
        const auto *bytes = static_cast<const std::uint8_t *>(ptrs[i]);
        ASSERT_EQ(bytes[0], static_cast<std::uint8_t>(i & 0xFF));
        ASSERT_EQ(bytes[kBlockSize - 1], static_cast<std::uint8_t>((i >> 8) & 0xFF));
        ASSERT_EQ(seg.deallocate(ptrs[i]), 0);
    }
}

TEST_F(SegregatedBintestSuite, test_chaos_stress) {
    auto &seg = arena.get_seg();

    std::mt19937 rng(1337);
    std::uniform_int_distribution<std::size_t> size_dist(8, 4000);
    std::uniform_int_distribution<std::size_t> op_dist(0, 9);

    struct AllocRecord {
        void *ptr;
        std::size_t size;
        uint8_t pattern;
    };

    std::vector<AllocRecord> records;
    constexpr std::size_t NUM_OPERATIONS = 5000;

    for (std::size_t i = 0; i < NUM_OPERATIONS; ++i) {
        const std::size_t op = op_dist(rng);

        if (op <= 5 || records.empty()) {
            const std::size_t sz = size_dist(rng);
            void *p = seg.allocate(sz);
            ASSERT_NE(p, nullptr);
            const auto pattern = static_cast<uint8_t>(rng() & 0xFF);
            fill_pattern(p, sz, pattern);
            records.push_back({p, sz, pattern});
        } else {
            std::uniform_int_distribution<std::size_t> index_dist(0, records.size() - 1);
            const std::size_t idx = index_dist(rng);
            const auto record = records[idx];

            ASSERT_TRUE(verify_pattern(record.ptr, record.size, record.pattern));
            ASSERT_EQ(seg.deallocate(record.ptr), 0);

            records[idx] = records.back();
            records.pop_back();
        }
    }

    for (const auto &record : records) {
        EXPECT_TRUE(verify_pattern(record.ptr, record.size, record.pattern));
        EXPECT_EQ(seg.deallocate(record.ptr), 0);
    }
}

TEST(PublicCApiTest, MallocCallocReallocAlignedAlloc) {
    void *p1 = ll_malloc(24);
    ASSERT_NE(p1, nullptr);
    EXPECT_GE(ll_usable_size(p1), 24u);
    std::memset(p1, 0x11, 24);

    // Grow small -> larger small
    void *p2 = ll_realloc(p1, 500);
    ASSERT_NE(p2, nullptr);
    EXPECT_GE(ll_usable_size(p2), 500u);
    for (std::size_t i = 0; i < 24; ++i) {
        EXPECT_EQ(static_cast<const std::uint8_t *>(p2)[i], 0x11);
    }

    // Grow small -> custom
    void *p3 = ll_realloc(p2, 8192);
    ASSERT_NE(p3, nullptr);
    EXPECT_EQ(ll_usable_size(p3), 8192u);
    for (std::size_t i = 0; i < 24; ++i) {
        EXPECT_EQ(static_cast<const std::uint8_t *>(p3)[i], 0x11);
    }

    // Shrink custom -> small
    void *p4 = ll_realloc(p3, 16);
    ASSERT_NE(p4, nullptr);
    EXPECT_GE(ll_usable_size(p4), 16u);
    for (std::size_t i = 0; i < 16; ++i) {
        EXPECT_EQ(static_cast<const std::uint8_t *>(p4)[i], 0x11);
    }
    ll_free(p4);

    // Calloc zero-init & overflow guard
    auto *arr = static_cast<std::uint64_t *>(ll_calloc(64, sizeof(std::uint64_t)));
    ASSERT_NE(arr, nullptr);
    for (std::size_t i = 0; i < 64; ++i) {
        EXPECT_EQ(arr[i], 0u);
    }
    ll_free(arr);
    EXPECT_EQ(ll_calloc(std::numeric_limits<std::size_t>::max(), 2), nullptr);

    // Aligned alloc (small, page, > page)
    void *a1 = ll_aligned_alloc(64, 100);
    ASSERT_NE(a1, nullptr);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(a1) % 64, 0u);
    ll_free(a1);

    void *a2 = ll_aligned_alloc(65536, 4096);
    ASSERT_NE(a2, nullptr);
    EXPECT_EQ(reinterpret_cast<std::uintptr_t>(a2) % 65536, 0u);
    std::memset(a2, 0xCD, 4096);
    ll_free(a2);

    // Invalid alignment rejected
    errno = 0;
    EXPECT_EQ(ll_aligned_alloc(24, 64), nullptr);
    EXPECT_EQ(errno, EINVAL);
    errno = 0;
    EXPECT_EQ(ll_aligned_alloc(0, 64), nullptr);
    EXPECT_EQ(errno, EINVAL);
}

TEST(PublicCApiTest, FullMallocCallocReallocEdgeCases) {
    // ll_malloc(0) returns a valid freeable 8-byte block; ll_free(nullptr) is a no-op.
    ll_free(nullptr);
    void *z = ll_malloc(0);
    ASSERT_NE(z, nullptr);
    EXPECT_EQ(ll_usable_size(z), 8u);
    std::memset(z, 0x55, 8);
    ll_free(z);

    // Overflow / huge ll_malloc sets ENOMEM and returns nullptr.
    errno = 0;
    EXPECT_EQ(ll_malloc(std::numeric_limits<std::size_t>::max()), nullptr);
    EXPECT_EQ(errno, ENOMEM);
    errno = 0;
    EXPECT_EQ(ll_malloc((std::size_t{1} << 63) + 1), nullptr);
    EXPECT_EQ(errno, ENOMEM);

    // ll_realloc(nullptr, sz) behaves like ll_malloc(sz).
    void *r1 = ll_realloc(nullptr, 48);
    ASSERT_NE(r1, nullptr);
    EXPECT_GE(ll_usable_size(r1), 48u);
    for (std::size_t i = 0; i < 48; ++i) {
        static_cast<std::uint8_t *>(r1)[i] = static_cast<std::uint8_t>(i);
    }

    // Small in-place shrink keeps same pointer and preserves data.
    void *r2 = ll_realloc(r1, 24);
    EXPECT_EQ(r2, r1);
    for (std::size_t i = 0; i < 24; ++i) {
        EXPECT_EQ(static_cast<const std::uint8_t *>(r2)[i], static_cast<std::uint8_t>(i));
    }

    // Small -> custom -> larger custom -> in-place custom shrink -> small.
    void *r3 = ll_realloc(r2, 3000);
    ASSERT_NE(r3, nullptr);
    EXPECT_EQ(ll_usable_size(r3), 3000u);
    for (std::size_t i = 0; i < 24; ++i) {
        EXPECT_EQ(static_cast<const std::uint8_t *>(r3)[i], static_cast<std::uint8_t>(i));
    }
    std::memset(static_cast<std::byte *>(r3) + 24, 0x7E, 3000 - 24);

    void *r4 = ll_realloc(r3, 8192);
    ASSERT_NE(r4, nullptr);
    EXPECT_EQ(ll_usable_size(r4), 8192u);
    for (std::size_t i = 0; i < 24; ++i) {
        EXPECT_EQ(static_cast<const std::uint8_t *>(r4)[i], static_cast<std::uint8_t>(i));
    }
    EXPECT_EQ(static_cast<const std::uint8_t *>(r4)[2999], 0x7E);

    // Shrink custom >= old_size / 2 stays in-place.
    void *r5 = ll_realloc(r4, 4096);
    EXPECT_EQ(r5, r4);

    // Shrink custom < old_size / 2 moves to smaller allocation and preserves prefix.
    void *r6 = ll_realloc(r5, 512);
    ASSERT_NE(r6, nullptr);
    EXPECT_NE(r6, r5);
    EXPECT_EQ(ll_usable_size(r6), 512u);
    for (std::size_t i = 0; i < 24; ++i) {
        EXPECT_EQ(static_cast<const std::uint8_t *>(r6)[i], static_cast<std::uint8_t>(i));
    }

    // ll_realloc(ptr, 0) frees ptr and returns nullptr.
    EXPECT_EQ(ll_realloc(r6, 0), nullptr);
    EXPECT_EQ(ll_usable_size(r6), 0u);

    // ll_realloc on foreign pointer fails cleanly with EINVAL.
    int stack_var = 99;
    errno = 0;
    EXPECT_EQ(ll_realloc(&stack_var, 64), nullptr);
    EXPECT_EQ(errno, EINVAL);

    // ll_calloc edge cases: zero counts, small recycled zeroing, and large (>2048 B) lazy-zeroed mmap.
    void *c0 = ll_calloc(0, 0);
    ASSERT_NE(c0, nullptr);
    ll_free(c0);

    void *c_zero_n = ll_calloc(0, 1024);
    ASSERT_NE(c_zero_n, nullptr);
    ll_free(c_zero_n);

    // Dirty a 128B block, free it, then verify ll_calloc zeroes recycled small memory.
    void *dirty = ll_malloc(128);
    ASSERT_NE(dirty, nullptr);
    std::memset(dirty, 0xAB, 128);
    ll_free(dirty);
    auto *c_small = static_cast<std::uint8_t *>(ll_calloc(128, 1));
    ASSERT_NE(c_small, nullptr);
    for (std::size_t i = 0; i < 128; ++i) {
        EXPECT_EQ(c_small[i], 0u);
    }
    ll_free(c_small);

    // Large ll_calloc (> 2048 B) comes from anonymous mmap and must read as all zeroes.
    constexpr std::size_t kLargeBytes = 16384;
    auto *c_large = static_cast<std::uint8_t *>(ll_calloc(kLargeBytes, 1));
    ASSERT_NE(c_large, nullptr);
    for (std::size_t i = 0; i < kLargeBytes; ++i) {
        ASSERT_EQ(c_large[i], 0u);
    }
    ll_free(c_large);

    errno = 0;
    EXPECT_EQ(ll_calloc(std::numeric_limits<std::size_t>::max(), 2), nullptr);
    EXPECT_EQ(errno, ENOMEM);
}
