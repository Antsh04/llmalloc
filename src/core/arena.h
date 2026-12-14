//
// Created by antsh04 on 6/16/26.
//

#ifndef LLMALLOC_ARENA_H
#define LLMALLOC_ARENA_H

#include <core/arena_page_request_return_struct.h>
#include <core/mmap.h>
#include <core/radix_tree.h>
#include <core/run_time_variable.h>
#include <core/segregated_bins.h>
#include <cstddef>
#include <cstdint>

namespace mm_arena::core {
    struct ChunkHeader {
        std::uint64_t page_bitmap[8];
        std::uint16_t free_pages;
        std::uint8_t l1_status;
        bool huge_tlb_used;
        Chunk *prev;
        Chunk *next;
    };

    struct Chunk {
        static constexpr std::size_t kChunkBytes = huge_page_size; // 2 MiB
        static constexpr std::size_t kTotalPages = kChunkBytes / run_time_variables::page_size; // 512
        static constexpr std::size_t kMetadataPages = 16; // 65,536 bytes
        static constexpr std::size_t kDataPages = kTotalPages - kMetadataPages; // 496
        static constexpr std::size_t kHeaderReserveBytes = 2048;

        ChunkHeader hdr;
        std::byte reserved[kHeaderReserveBytes - sizeof(ChunkHeader)];
        page_metadata metas[kDataPages];
    };

    static_assert(sizeof(ChunkHeader) <= Chunk::kHeaderReserveBytes,
                  "ChunkHeader exceeds reserved space");
    static_assert(sizeof(Chunk) == Chunk::kMetadataPages * run_time_variables::page_size,
                  "Chunk metadata must occupy exact metadata pages");

    struct CustomChunkMeta {
        void *map_base;
        void *user_ptr;
        std::size_t user_size;
        std::size_t mapped_size;
        bool huge_tlb_used;
        CustomChunkMeta *prev;
        CustomChunkMeta *next;
    };

    class arena_manager {
    private:
        segregated_bin seg;
        RadixTree radix_tree_;
        Chunk *available_chunks_ = nullptr;
        Chunk *full_chunks_ = nullptr;
        CustomChunkMeta *custom_chunks_ = nullptr;
        std::size_t empty_chunk_count_ = 0;
        bool initialized_ = false;

        [[nodiscard]] Chunk *create_chunk();
        void destroy_chunk(Chunk *c) noexcept;
        static void link_chunk(Chunk *&head, Chunk *c) noexcept;
        static void unlink_chunk(Chunk *&head, Chunk *c) noexcept;

    public:
        arena_manager() = default;
        ~arena_manager();

        arena_manager(const arena_manager &) = delete;
        arena_manager &operator=(const arena_manager &) = delete;
        arena_manager(arena_manager &&) = delete;
        arena_manager &operator=(arena_manager &&) = delete;

        void arena_init(std::size_t sz = 0);
        void reset() noexcept;

        [[nodiscard]]
        segregated_bin &get_seg() { return seg; }

        [[nodiscard]]
        const RadixTree &get_radix_tree() const noexcept { return radix_tree_; }

        [[nodiscard]]
        arena_page_request_return allocate_pages(const page_metadata &prototype, uint8_t n);

        [[nodiscard]]
        int deallocate(void *page_meta_ptr);

        [[nodiscard]]
        page_metadata *allocate_single_page(const page_metadata &prototype);

        [[nodiscard]]
        void *allocate_new_custom_chunk(std::size_t s, std::size_t alignment = run_time_variables::page_size);

        [[nodiscard]]
        int deallocate_custom_chunk(void *ptr, CustomChunkMeta *meta);
    };
}

#endif //LLMALLOC_ARENA_H
