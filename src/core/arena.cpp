//
// Created by antsh04 on 6/16/26.
//

#include "arena.h"
#include <bit>
#include <cassert>
#include <cstdint>
#include <core/mmap.h>
#include <core/page_metadata_footer.h>
#include <core/run_time_variable.h>
#include <cstring>
#include <limits>
#include <new>

namespace mm_arena::core {
    arena_manager::~arena_manager() {
        reset();
    }

    void arena_manager::reset() noexcept {
        CustomChunkMeta *cm = custom_chunks_;
        while (cm) {
            CustomChunkMeta *next = cm->next;
            mun_pages(cm->map_base, cm->mapped_size, cm->huge_tlb_used);
            cm = next;
        }
        custom_chunks_ = nullptr;

        Chunk *c = available_chunks_;
        while (c) {
            Chunk *next = c->hdr.next;
            destroy_chunk(c);
            c = next;
        }
        available_chunks_ = nullptr;

        c = full_chunks_;
        while (c) {
            Chunk *next = c->hdr.next;
            destroy_chunk(c);
            c = next;
        }
        full_chunks_ = nullptr;
        empty_chunk_count_ = 0;

        for (std::size_t i = 0; i < segregated_bin::num_bins; ++i) {
            seg.bin[i] = bin_metadata{};
        }
        seg.ar = nullptr;

        radix_tree_.destroy();
        initialized_ = false;
    }

    void arena_manager::link_chunk(Chunk *&head, Chunk *c) noexcept {
        c->hdr.prev = nullptr;
        c->hdr.next = head;
        if (head) {
            head->hdr.prev = c;
        }
        head = c;
    }

    void arena_manager::unlink_chunk(Chunk *&head, Chunk *c) noexcept {
        if (c->hdr.prev) {
            c->hdr.prev->hdr.next = c->hdr.next;
        } else if (head == c) {
            head = c->hdr.next;
        }
        if (c->hdr.next) {
            c->hdr.next->hdr.prev = c->hdr.prev;
        }
        c->hdr.prev = nullptr;
        c->hdr.next = nullptr;
    }

    Chunk *arena_manager::create_chunk() {
        std::pair<void *, bool> mapped = mm_arena::core::map_pages(Chunk::kChunkBytes);
        auto *c = static_cast<Chunk *>(mapped.first);

        std::memset(&c->hdr, 0, sizeof(ChunkHeader));
        c->hdr.free_pages = static_cast<std::uint16_t>(Chunk::kDataPages);
        c->hdr.huge_tlb_used = mapped.second;
        // 496 = 7 * 64 + 48, so bits 48..63 in page_bitmap[7] are permanently unavailable.
        c->hdr.page_bitmap[7] = ~((1ULL << 48) - 1);

        link_chunk(available_chunks_, c);
        ++empty_chunk_count_;
        return c;
    }

    void arena_manager::destroy_chunk(Chunk *c) noexcept {
        if (!c) {
            return;
        }
        const bool huge = c->hdr.huge_tlb_used;
        mm_arena::core::mun_pages(static_cast<void *>(c), Chunk::kChunkBytes, huge);
    }

    void arena_manager::arena_init(const std::size_t /*sz*/) {
        if (initialized_) {
            reset();
        }
        assert(mm_arena::core::page_size() == run_time_variables::page_size &&
               "llmalloc requires a 4096-byte OS base page size");

        seg.ar = this;
        Chunk *initial_chunk = create_chunk();

        for (uint8_t i = 3; i <= 11; i++) {
            const uint8_t index = static_cast<uint8_t>(i - 3);
            bin_metadata &cur_bin = this->seg.bin[index];
            cur_bin = bin_metadata{};
            cur_bin.arena = this;

            page_metadata proto{};
            proto.log2_size = i;
            proto.bin_index = index;
            proto.free_count = static_cast<uint16_t>(run_time_variables::page_size >> i);

            for (uint8_t j = 0; j < 8; ++j) {
                proto.page_block_bitmap[j] = UINT64_MAX;
            }

            const auto full_free_registers = static_cast<uint8_t>(proto.free_count >> 6);
            const auto remaining_free_bits = static_cast<uint8_t>(proto.free_count & 63);

            proto.register_status = UINT8_MAX;
            for (uint8_t j = 0; j < full_free_registers; ++j) {
                proto.page_block_bitmap[j] = 0;
                proto.register_status = static_cast<uint8_t>(proto.register_status & ~(1u << j));
            }
            if (remaining_free_bits) {
                proto.page_block_bitmap[full_free_registers] = ~((1ULL << remaining_free_bits) - 1);
                proto.register_status = static_cast<uint8_t>(
                    proto.register_status & ~(1u << full_free_registers));
            }

            cur_bin.prototype = proto;

            // Claim page `index` directly from initial_chunk for active_page.
            initial_chunk->hdr.page_bitmap[0] |= (1ULL << index);
            --initial_chunk->hdr.free_pages;
            if (index == 0) {
                --empty_chunk_count_;
            }

            page_metadata *pm = &initial_chunk->metas[index];
            std::memcpy(pm, &proto, sizeof(page_metadata));
            pm->chunk = initial_chunk;
            pm->page_base = reinterpret_cast<std::byte *>(initial_chunk) +
                            ((Chunk::kMetadataPages + index) << run_time_variables::page_size_log2);

            if (!radix_tree_.set(pm->page_base, RadixTree::encode_page(pm))) {
                throw std::bad_alloc();
            }
            cur_bin.active_page = pm;
        }

        initialized_ = true;
    }

    page_metadata *arena_manager::allocate_single_page(const page_metadata &prototype) {
        Chunk *c = available_chunks_;
        if (!c) [[unlikely]] {
            try {
                c = create_chunk();
            } catch (const std::bad_alloc &) {
                return nullptr;
            }
        }

        const bool was_empty = (c->hdr.free_pages == Chunk::kDataPages);

        const auto word_idx = static_cast<uint8_t>(
            std::countr_zero(static_cast<unsigned int>(static_cast<uint8_t>(~c->hdr.l1_status))));
        std::uint64_t &bitmap = c->hdr.page_bitmap[word_idx];
        const auto bit_idx = static_cast<uint8_t>(std::countr_zero(~bitmap));

        bitmap |= (1ULL << bit_idx);
        if (bitmap == UINT64_MAX) [[unlikely]] {
            c->hdr.l1_status |= static_cast<uint8_t>(1u << word_idx);
        }

        if (was_empty) {
            --empty_chunk_count_;
        }
        --c->hdr.free_pages;
        if (c->hdr.free_pages == 0) [[unlikely]] {
            unlink_chunk(available_chunks_, c);
            link_chunk(full_chunks_, c);
        }

        const std::size_t page_idx = (static_cast<std::size_t>(word_idx) << 6) | bit_idx;
        page_metadata *pm = &c->metas[page_idx];
        std::memcpy(pm, &prototype, sizeof(page_metadata));
        pm->chunk = c;
        pm->page_base = reinterpret_cast<std::byte *>(c) +
                        ((Chunk::kMetadataPages + page_idx) << run_time_variables::page_size_log2);

        if (!radix_tree_.set(pm->page_base, RadixTree::encode_page(pm))) {
            // Roll back page bit if radix allocation failed.
            bitmap &= ~(1ULL << bit_idx);
            c->hdr.l1_status = static_cast<uint8_t>(c->hdr.l1_status & ~(1u << word_idx));
            if (c->hdr.free_pages == 0) {
                unlink_chunk(full_chunks_, c);
                link_chunk(available_chunks_, c);
            }
            ++c->hdr.free_pages;
            if (c->hdr.free_pages == Chunk::kDataPages) {
                ++empty_chunk_count_;
            }
            return nullptr;
        }

        return pm;
    }

    arena_page_request_return arena_manager::allocate_pages(const page_metadata &prototype, uint8_t n) {
        arena_page_request_return ret{};
        if (n == 0) {
            n = 1;
        }

        ret.active_page = allocate_single_page(prototype);
        if (!ret.active_page) {
            return ret;
        }
        ret.active_page->next = nullptr;
        ret.active_page->prev = nullptr;

        if (n > 1) {
            ret.partial_page = allocate_single_page(prototype);
            if (ret.partial_page) {
                ret.partial_page->prev = nullptr;
                page_metadata *prev = ret.partial_page;

                for (uint8_t i = 2; i < n; ++i) {
                    page_metadata *cur = allocate_single_page(prototype);
                    if (!cur) {
                        break;
                    }
                    prev->next = cur;
                    cur->prev = prev;
                    prev = cur;
                }

                ret.partial_end = prev;
                ret.partial_end->next = nullptr;
            }
        }

        return ret;
    }

    int arena_manager::deallocate(void *page_meta_ptr) {
        if (!page_meta_ptr) {
            return -1;
        }

        auto *pm = static_cast<page_metadata *>(page_meta_ptr);
        Chunk *c = pm->chunk;
        if (!c) {
            return -1;
        }

        radix_tree_.clear(pm->page_base);

        const auto page_idx = static_cast<std::size_t>(pm - c->metas);
        const auto word_idx = static_cast<uint8_t>(page_idx >> 6);
        const auto bit_idx = static_cast<uint8_t>(page_idx & 63);

        const bool was_full = (c->hdr.free_pages == 0);
        c->hdr.page_bitmap[word_idx] &= ~(1ULL << bit_idx);
        c->hdr.l1_status = static_cast<uint8_t>(c->hdr.l1_status & ~(1u << word_idx));
        ++c->hdr.free_pages;

        if (was_full) [[unlikely]] {
            unlink_chunk(full_chunks_, c);
            link_chunk(available_chunks_, c);
        }

        if (c->hdr.free_pages == Chunk::kDataPages) {
            ++empty_chunk_count_;
            if (empty_chunk_count_ > 1) {
                unlink_chunk(available_chunks_, c);
                --empty_chunk_count_;
                destroy_chunk(c);
            }
        }

        return 0;
    }

    void *arena_manager::allocate_new_custom_chunk(std::size_t s, std::size_t alignment) {
        if (s == 0) {
            s = run_time_variables::page_size;
        }
        if (alignment < run_time_variables::page_size) {
            alignment = run_time_variables::page_size;
        }
        if (!std::has_single_bit(alignment)) {
            return nullptr;
        }

        const std::size_t extra_align = (alignment > run_time_variables::page_size) ? alignment : 0;
        if (s > std::numeric_limits<std::size_t>::max() - run_time_variables::page_size - extra_align) {
            return nullptr;
        }

        const std::size_t mapped_size = mm_arena::core::align_to_base(s + extra_align);
        void *map_base = nullptr;
        bool huge_tlb_used = false;
        try {
            auto mapped = mm_arena::core::map_pages(mapped_size);
            map_base = mapped.first;
            huge_tlb_used = mapped.second;
        } catch (const std::bad_alloc &) {
            return nullptr;
        }

        const std::uintptr_t raw = reinterpret_cast<std::uintptr_t>(map_base);
        const std::uintptr_t aligned_addr = (raw + alignment - 1) & ~(alignment - 1);
        void *user_ptr = reinterpret_cast<void *>(aligned_addr);

        auto *meta = static_cast<CustomChunkMeta *>(seg.allocate(sizeof(CustomChunkMeta)));
        if (!meta) {
            mm_arena::core::mun_pages(map_base, mapped_size, huge_tlb_used);
            return nullptr;
        }

        meta->map_base = map_base;
        meta->user_ptr = user_ptr;
        meta->user_size = s;
        meta->mapped_size = mapped_size;
        meta->huge_tlb_used = huge_tlb_used;
        meta->prev = nullptr;
        meta->next = custom_chunks_;

        if (!radix_tree_.set(user_ptr, RadixTree::encode_custom(meta))) {
            (void)seg.deallocate(meta);
            mm_arena::core::mun_pages(map_base, mapped_size, huge_tlb_used);
            return nullptr;
        }

        if (custom_chunks_) {
            custom_chunks_->prev = meta;
        }
        custom_chunks_ = meta;
        return user_ptr;
    }

    int arena_manager::deallocate_custom_chunk(void *ptr, CustomChunkMeta *meta) {
        if (!meta || meta->user_ptr != ptr) {
            return -1;
        }

        radix_tree_.clear(meta->user_ptr);

        if (meta->prev) {
            meta->prev->next = meta->next;
        } else if (custom_chunks_ == meta) {
            custom_chunks_ = meta->next;
        }
        if (meta->next) {
            meta->next->prev = meta->prev;
        }

        void *map_base = meta->map_base;
        const std::size_t mapped_size = meta->mapped_size;
        const bool huge_tlb_used = meta->huge_tlb_used;

        (void)seg.deallocate(meta);
        mm_arena::core::mun_pages(map_base, mapped_size, huge_tlb_used);
        return 0;
    }
}
