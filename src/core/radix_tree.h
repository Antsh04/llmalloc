#ifndef LLMALLOC_RADIX_TREE_H
#define LLMALLOC_RADIX_TREE_H

#include <atomic>
#include <core/run_time_variable.h>
#include <cstddef>
#include <cstdint>

namespace mm_arena::core {
    class RadixTree {
    public:
        static constexpr std::size_t kBitsPerLevel = 12;
        static constexpr std::size_t kFanout = 1ULL << kBitsPerLevel; // 4096
        static constexpr std::uintptr_t kLevelMask = kFanout - 1;
        static constexpr std::uintptr_t kCustomTag = 1ULL;
        static constexpr std::uintptr_t kPtrMask = ~kCustomTag;

        struct Node {
            std::atomic<std::uintptr_t> entries[kFanout];
        };

        static_assert(std::atomic<std::uintptr_t>::is_always_lock_free);
        static_assert(sizeof(Node) == kFanout * sizeof(std::uintptr_t));

        RadixTree() = default;

        ~RadixTree();

        RadixTree(const RadixTree &) = delete;

        RadixTree &operator=(const RadixTree &) = delete;

        RadixTree(RadixTree &&) = delete;

        RadixTree &operator=(RadixTree &&) = delete;

        [[nodiscard]] inline std::uintptr_t lookup(const void *ptr) const noexcept {
            if (ptr == nullptr) [[unlikely]] {
                return 0;
            }
            const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(ptr);
            if ((addr >> 48) != 0) [[unlikely]] {
                return 0;
            }

            const Node *l1 = root_.load(std::memory_order_acquire);
            if (!l1) [[unlikely]] {
                return 0;
            }

            const std::uintptr_t pfn = addr >> run_time_variables::page_size_log2;
            const std::size_t idx1 = (pfn >> (2 * kBitsPerLevel)) & kLevelMask;
            const std::uintptr_t l2_raw = l1->entries[idx1].load(std::memory_order_acquire);
            if (l2_raw == 0) [[unlikely]] {
                return 0;
            }

            const auto *l2 = reinterpret_cast<const Node *>(l2_raw);
            const std::size_t idx2 = (pfn >> kBitsPerLevel) & kLevelMask;
            const std::uintptr_t l3_raw = l2->entries[idx2].load(std::memory_order_acquire);
            if (l3_raw == 0) [[unlikely]] {
                return 0;
            }

            const auto *l3 = reinterpret_cast<const Node *>(l3_raw);
            const std::size_t idx3 = pfn & kLevelMask;
            return l3->entries[idx3].load(std::memory_order_acquire);
        }

        [[nodiscard]] bool set(const void *page_addr, std::uintptr_t tagged_val) noexcept;

        void clear(const void *page_addr) noexcept;

        void destroy() noexcept;

        [[nodiscard]] static constexpr bool is_custom(std::uintptr_t val) noexcept {
            return (val & kCustomTag) != 0;
        }

        template<typename T>
        [[nodiscard]] static T *decode(std::uintptr_t val) noexcept {
            return reinterpret_cast<T *>(val & kPtrMask);
        }

        [[nodiscard]] static std::uintptr_t encode_page(void *pm) noexcept {
            return reinterpret_cast<std::uintptr_t>(pm);
        }

        [[nodiscard]] static std::uintptr_t encode_custom(void *cm) noexcept {
            return reinterpret_cast<std::uintptr_t>(cm) | kCustomTag;
        }

    private:
        std::atomic<Node *> root_{nullptr};

        [[nodiscard]] static Node *alloc_node() noexcept;

        static void free_node(Node *node) noexcept;

        [[nodiscard]] static Node *get_or_create_child(std::atomic<std::uintptr_t> &slot) noexcept;
    };
}

#endif //LLMALLOC_RADIX_TREE_H
