#include "core/radix_tree.h"
#include "core/run_time_variable.h"
#include <sys/mman.h>

namespace mm_arena::core {
    RadixTree::~RadixTree() {
        destroy();
    }

    RadixTree::Node *RadixTree::alloc_node() noexcept {
        void *p = ::mmap(nullptr, sizeof(Node), PROT_READ | PROT_WRITE,
                         MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (p == MAP_FAILED) {
            return nullptr;
        }
        return static_cast<Node *>(p);
    }

    void RadixTree::free_node(Node *node) noexcept {
        if (node) {
            ::munmap(node, sizeof(Node));
        }
    }

    RadixTree::Node *RadixTree::get_or_create_child(std::atomic<std::uintptr_t> &slot) noexcept {
        std::uintptr_t existing = slot.load(std::memory_order_acquire);
        if (existing != 0) {
            return reinterpret_cast<Node *>(existing);
        }

        Node *fresh = alloc_node();
        if (!fresh) {
            return nullptr;
        }

        std::uintptr_t expected = 0;
        const std::uintptr_t desired = reinterpret_cast<std::uintptr_t>(fresh);
        if (!slot.compare_exchange_strong(expected, desired,
                                          std::memory_order_acq_rel,
                                          std::memory_order_acquire)) {
            free_node(fresh);
            return reinterpret_cast<Node *>(expected);
        }
        return fresh;
    }

    bool RadixTree::set(const void *page_addr, std::uintptr_t tagged_val) noexcept {
        if (page_addr == nullptr) {
            return false;
        }
        const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(page_addr);
        if ((addr >> 48) != 0) {
            return false;
        }

        Node *l1 = root_.load(std::memory_order_acquire);
        if (!l1) {
            Node *fresh = alloc_node();
            if (!fresh) {
                return false;
            }
            Node *expected = nullptr;
            if (!root_.compare_exchange_strong(expected, fresh,
                                               std::memory_order_acq_rel,
                                               std::memory_order_acquire)) {
                free_node(fresh);
                l1 = expected;
            } else {
                l1 = fresh;
            }
        }

        const std::uintptr_t pfn = addr >> run_time_variables::page_size_log2;
        const std::size_t idx1 = (pfn >> (2 * kBitsPerLevel)) & kLevelMask;
        Node *l2 = get_or_create_child(l1->entries[idx1]);
        if (!l2) {
            return false;
        }

        const std::size_t idx2 = (pfn >> kBitsPerLevel) & kLevelMask;
        Node *l3 = get_or_create_child(l2->entries[idx2]);
        if (!l3) {
            return false;
        }

        const std::size_t idx3 = pfn & kLevelMask;
        l3->entries[idx3].store(tagged_val, std::memory_order_release);
        return true;
    }

    void RadixTree::clear(const void *page_addr) noexcept {
        if (page_addr == nullptr) {
            return;
        }
        const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(page_addr);
        if ((addr >> 48) != 0) {
            return;
        }

        Node *l1 = root_.load(std::memory_order_acquire);
        if (!l1) {
            return;
        }

        const std::uintptr_t pfn = addr >> run_time_variables::page_size_log2;
        const std::size_t idx1 = (pfn >> (2 * kBitsPerLevel)) & kLevelMask;
        const std::uintptr_t l2_raw = l1->entries[idx1].load(std::memory_order_acquire);
        if (l2_raw == 0) {
            return;
        }

        auto *l2 = reinterpret_cast<Node *>(l2_raw);
        const std::size_t idx2 = (pfn >> kBitsPerLevel) & kLevelMask;
        const std::uintptr_t l3_raw = l2->entries[idx2].load(std::memory_order_acquire);
        if (l3_raw == 0) {
            return;
        }

        auto *l3 = reinterpret_cast<Node *>(l3_raw);
        const std::size_t idx3 = pfn & kLevelMask;
        l3->entries[idx3].store(0, std::memory_order_release);
    }

    void RadixTree::destroy() noexcept {
        Node *l1 = root_.exchange(nullptr, std::memory_order_acq_rel);
        if (!l1) {
            return;
        }

        for (std::size_t i = 0; i < kFanout; ++i) {
            const std::uintptr_t l2_raw = l1->entries[i].load(std::memory_order_relaxed);
            if (l2_raw == 0) {
                continue;
            }
            auto *l2 = reinterpret_cast<Node *>(l2_raw);
            for (std::size_t j = 0; j < kFanout; ++j) {
                const std::uintptr_t l3_raw = l2->entries[j].load(std::memory_order_relaxed);
                if (l3_raw != 0) {
                    free_node(reinterpret_cast<Node *>(l3_raw));
                }
            }
            free_node(l2);
        }
        free_node(l1);
    }
}
