//
// Created by antsh04 on 7/1/26.
//
#include<gtest/gtest.h>
#include<vector>
#include<core/arena.h>
#include<cstring>
#include<core/run_time_variable.h>
#include<random>

constexpr std::size_t DEFAULT_POOL_SIZE = 512 * 1024 * 1024;
using mm_arena::core::arena_manager;

class SegregatedBintestSuite : public::testing::Test {
protected:
    arena_manager arena;
    std::vector<void *> ptr;

public:
    void SetUp() override {
        arena.arena_init(DEFAULT_POOL_SIZE);
    }

    bool is_aligned(void *ptr, std::size_t alignment = 8) {
        return (reinterpret_cast<uintptr_t>(ptr) % alignment) == 0;
    }

    void fill_pattern(void *ptr, std::size_t size, uint8_t payload) {
        std::memset(ptr, payload, size);
    }

    bool verify_pattern(void *ptr, std::size_t size, uint8_t payload) {
        auto *bytes = static_cast<uint8_t *>(ptr);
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


        EXPECT_TRUE(is_aligned(ptr1, 8)) << "Block 1 not 8-byte aligned at size " << sz;
        EXPECT_TRUE(is_aligned(ptr2, 8)) << "Block 2 not 8-byte aligned at size " << (sz - 1);


        fill_pattern(ptr1, sz, 0xAA);
        fill_pattern(ptr2, sz, 0xBB);


        EXPECT_TRUE(verify_pattern(ptr1, sz, 0xAA)) << " Pattern verification failed for Block 1 at size " << sz;
        EXPECT_TRUE(verify_pattern(ptr2, sz, 0xBB)) << "Pattern verification failed for Block 2 at size " << (sz - 1);

        seg.deallocate(ptr1);
        seg.deallocate(ptr2);
        seg.deallocate(ptr3);
    }
}


TEST_F(SegregatedBintestSuite, test_page_annihilation) {
    auto &seg = arena.get_seg();
    std::size_t block_size = 32;

    std::size_t max_blocks = (run_time_variables::page_size - run_time_variables::page_metadata_size) / block_size;
    std::vector<void *> all_ptrs;

    for (std::size_t i = 0; i < max_blocks * 2; ++i) {
        void *p = seg.allocate(block_size);
        ASSERT_NE(p, nullptr) << "Failed to allocate block at index " << i;
        all_ptrs.push_back(p);
    }

    std::map<uintptr_t, std::vector<void *> > page_buckets;
    uintptr_t page_mask = ~(run_time_variables::page_size - 1);

    for (void *p: all_ptrs) {
        uintptr_t page_base = reinterpret_cast<uintptr_t>(p) & page_mask;
        page_buckets[page_base].push_back(p);
    }

    ASSERT_EQ(page_buckets.size(), 2) << "Test setup failed: Expected exactly 2 pages to be spawned, but got " <<
            page_buckets.size();

    auto it = page_buckets.begin();
    auto &page1_blocks = it->second;
    it++;
    auto &page2_blocks = it->second;

    for (void *p: page2_blocks) {
        EXPECT_EQ(seg.deallocate(p), 0) << "Deallocation failed for a block on Page 2";
    }

    for (std::size_t i = 0; i < page1_blocks.size() - 1; ++i) {
        EXPECT_EQ(seg.deallocate(page1_blocks[i]), 0) << "Deallocation failed during Page 1 draining at index " << i;
    }

    void *final_block = page1_blocks.back();
    EXPECT_EQ(seg.deallocate(final_block), 0) << "Final deallocation failed to annihilate Page 1";
}


TEST_F(SegregatedBintestSuite, test_list_transitions) {
    auto &seg = arena.get_seg();
    std::size_t block_size = 128;
    std::size_t blocks_per_page = (run_time_variables::page_size - run_time_variables::page_metadata_size) / block_size;

    std::vector<void *> ptrs;

    for (std::size_t i = 0; i < blocks_per_page + 2; ++i) {
        void *p = seg.allocate(block_size);
        ASSERT_NE(p, nullptr) << "Allocation failed during state transition setup at index " << i;
        ptrs.push_back(p);
    }

    std::map<uintptr_t, std::vector<void *> > page_buckets;
    uintptr_t page_mask = ~(run_time_variables::page_size - 1);
    for (void *p: ptrs) {
        uintptr_t page_base = reinterpret_cast<uintptr_t>(p) & page_mask;
        page_buckets[page_base].push_back(p);
    }

    ASSERT_EQ(page_buckets.size(), 2) << "Expected exactly 2 pages to transition between.";

    auto it = page_buckets.begin();
    auto &first_page_blocks = it->second;
    it++;
    auto &second_page_blocks = it->second;

    auto &full_page_blocks = (first_page_blocks.size() == blocks_per_page) ? first_page_blocks : second_page_blocks;
    auto &active_page_blocks = (first_page_blocks.size() == blocks_per_page) ? second_page_blocks : first_page_blocks;

    ASSERT_EQ(full_page_blocks.size(), blocks_per_page) <<
            "Internal state error: Could not isolate a completely full page.";

    auto block_to_rip = full_page_blocks[0];
    EXPECT_EQ(seg.deallocate(block_to_rip), 0);

    for (std::size_t i = 1; i < full_page_blocks.size(); ++i) {
        EXPECT_EQ(seg.deallocate(full_page_blocks[i]), 0) << "Failed to clean up block at index " << i <<
                " on transitioned page";
    }

    for (void *p: active_page_blocks) {
        EXPECT_EQ(seg.deallocate(p), 0) << "Failed to clean up block on active spill-over page";
    }
}

TEST_F(SegregatedBintestSuite, test_custom_chunks) {
    auto &seg = arena.get_seg();

    // Custom chunk boundaries: sizes larger than 2048 bytes
    std::vector<std::size_t> custom_sizes = {2049, 4096, 8192, 1024 * 1024, 10 * 1024 * 1024};

    for (std::size_t sz: custom_sizes) {
        void *ptr = seg.allocate(sz);

        ASSERT_NE(ptr, nullptr) << "Custom chunk allocation failed for size: " << sz;

        fill_pattern(ptr, 16, 0xCC);

        // Target the last 16 bytes of the allocated block
        void *tail_ptr = static_cast<char *>(ptr) + sz - 16;
        fill_pattern(tail_ptr, 16, 0xDD);

        EXPECT_TRUE(verify_pattern(ptr, 16, 0xCC)) << "Head corruption detected for custom chunk of size " << sz;
        EXPECT_TRUE(verify_pattern(tail_ptr, 16, 0xDD)) << "Tail corruption detected for custom chunk of size " << sz;

        // 3. Verify deallocation is successful and safe
        int res = seg.deallocate(ptr);
        ASSERT_EQ(res, 0) << "Custom chunk deallocation failed for size: " << sz;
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
    const std::size_t NUM_OPERATIONS = 2000;

    for (std::size_t i = 0; i < NUM_OPERATIONS; ++i) {
        std::size_t op = op_dist(rng);

        if (op <= 5 || records.empty()) {
            std::size_t sz = size_dist(rng);
            void *p = seg.allocate(sz);

            if (p) {
                uint8_t pattern = static_cast<uint8_t>(rng() & 0xFF);
                fill_pattern(p, sz, pattern);
                records.push_back({p, sz, pattern});
            }
        } else {
            std::uniform_int_distribution<std::size_t> index_dist(0, records.size() - 1);
            std::size_t idx = index_dist(rng);
            auto record = records[idx];

            ASSERT_TRUE(verify_pattern(record.ptr, record.size, record.pattern))
                    << "Memory corruption detected!\n"
                    << "Iteration: " << i << "\n"
                    << "Pointer: " << record.ptr << "\n"
                    << "Size: " << record.size << "\n"
                    << "Expected Pattern: " << static_cast<int>(record.pattern);

            int res = seg.deallocate(record.ptr);
            ASSERT_EQ(res, 0) << "Chaos deallocation failed at iteration " << i << " for pointer " << record.ptr;

            records[idx] = records.back();
            records.pop_back();
        }
    }

    // Clean up remaining allocations at completion
    for (auto &record: records) {
        EXPECT_TRUE(verify_pattern(record.ptr, record.size, record.pattern)) << "Final sweep verification failed";
        int res = seg.deallocate(record.ptr);
        EXPECT_EQ(res, 0) << "Final sweep deallocation failed";
    }
}
