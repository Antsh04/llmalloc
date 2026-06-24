#include <gtest/gtest.h>
#include <vector>
#include <random>
#include <cstdint>
#include <cstddef>
#include "core/arena.h"

using mm_arena::core::arena_manager;

constexpr std::size_t MIN_SIZE = 32;
constexpr std::size_t MAX_SIZE = 2ULL * 1024ULL * 1024ULL * 100ULL;
constexpr std::size_t DEFAULT_POOL_SIZE = 1024 * 1024;

class ArenaAllocatorTestSuite : public ::testing::Test {
protected:
    arena_manager arena;
    std::vector<void*> tracked_ptrs;

    void SetUp() override {
        arena.arena_init(DEFAULT_POOL_SIZE); 
        tracked_ptrs.reserve(2000); 
    }


    void TearDown() override {
        for (void* ptr : tracked_ptrs) {
            if (ptr) {
                arena.deallocate(ptr);
            }
        }
        tracked_ptrs.clear();
    }

    void* safe_alloc(std::size_t sz) {
        void* ptr = arena.allocate(sz);
        if (ptr) {
            tracked_ptrs.push_back(ptr);
        }
        return ptr;
    }

    void safe_free(void* ptr) {
        if (!ptr) return;
        for (auto it = tracked_ptrs.begin(); it != tracked_ptrs.end(); ++it) {
            if (*it == ptr) {
                EXPECT_EQ(arena.deallocate(ptr), 0);
                *it = nullptr; // Neutralize reference slot
                break;
            }
        }
    }
};

// ----------------------------------------------------------------
// TEST 1: Minimum allocation boundary
// ----------------------------------------------------------------
TEST_F(ArenaAllocatorTestSuite, AttackMinBoundary) {
    EXPECT_EQ(arena.allocate(0), nullptr);
    EXPECT_EQ(arena.allocate(1), nullptr);
    EXPECT_EQ(arena.allocate(31), nullptr);

    void* valid_ptr = safe_alloc(MIN_SIZE);
    ASSERT_NE(valid_ptr, nullptr);
}


TEST_F(ArenaAllocatorTestSuite, AttackMaxBoundary) {
    EXPECT_EQ(arena.allocate(MAX_SIZE + 1), nullptr);

    void* max_ptr = arena.allocate(MAX_SIZE);
    if (max_ptr != nullptr) {
        tracked_ptrs.push_back(max_ptr);
    }
}

TEST_F(ArenaAllocatorTestSuite, AttackLeftMerge) {
    void* a = safe_alloc(128);
    void* b = safe_alloc(128);

    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);

    safe_free(a);
    safe_free(b);
}


TEST_F(ArenaAllocatorTestSuite, AttackRightMerge) {
    void* a = safe_alloc(128);
    void* b = safe_alloc(128);

    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);

    safe_free(b);
    safe_free(a);
}

TEST_F(ArenaAllocatorTestSuite, AttackTripleMerge) {
    void* a = safe_alloc(128);
    void* b = safe_alloc(128);
    void* c = safe_alloc(128);

    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    ASSERT_NE(c, nullptr);

    safe_free(a);
    safe_free(c);
    safe_free(b);
}


TEST_F(ArenaAllocatorTestSuite, AttackSplitBoundaries) {
    arena.arena_init(4096);

    for (int i = 0; i < 100; ++i) {
        void* p = safe_alloc(33);
        if (p) {
            safe_free(p);
        }
    }
}


TEST_F(ArenaAllocatorTestSuite, AttackFragmentationMinefield) {
    std::vector<void*> core_slots;
    for (int i = 0; i < 2000; ++i) {
        void* ptr = safe_alloc(64);
        ASSERT_NE(ptr, nullptr);
        core_slots.push_back(ptr);
    }

    for (int i = 1; i < 2000; i += 2) {
        safe_free(core_slots[i]);
    }

    for (int i = 0; i < 1000; ++i) {
        safe_alloc(128);
    }
}

TEST_F(ArenaAllocatorTestSuite, AttackCursorStress) {
    std::vector<void*> queue_window;
    for (int i = 0; i < 5000; ++i) {
        void* p = safe_alloc(64);
        if (p) {
            queue_window.push_back(p);
        }

        if (queue_window.size() > 10) {
            safe_free(queue_window.front());
            queue_window.erase(queue_window.begin());
        }
    }
}

TEST_F(ArenaAllocatorTestSuite, AttackRandomChaos) {
    std::mt19937 rng(42);
    std::uniform_int_distribution<int> op_dist(0, 99);
    std::uniform_int_distribution<std::size_t> size_dist(32, 1024);

    std::vector<void*> chaos_live;
    constexpr int OPS = 10000;

    for (int i = 0; i < OPS; ++i) {
        if (op_dist(rng) < 60 || chaos_live.empty()) {
            void* p = safe_alloc(size_dist(rng));
            if (p) {
                chaos_live.push_back(p);
            }
        } else {
            std::uniform_int_distribution<std::size_t> victim_dist(0, chaos_live.size() - 1);
            std::size_t idx = victim_dist(rng);

            safe_free(chaos_live[idx]);
            chaos_live[idx] = chaos_live.back();
            chaos_live.pop_back();
        }

    }
}

TEST_F(ArenaAllocatorTestSuite, AttackExhaustion) {
    arena.arena_init(4096);
    while (true) {
        void* p = safe_alloc(128);
        if (!p) {
            break; 
        }
    }
}

int main(int argc, char** argv) {
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
