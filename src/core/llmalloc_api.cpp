#include <llmalloc/llmalloc.h>
#include "core/arena.h"
#include <algorithm>
#include <bit>
#include <cerrno>
#include <cstring>
#include <limits>

namespace {
    mm_arena::core::arena_manager &default_arena() {
        static mm_arena::core::arena_manager instance;
        static const bool initialized = [&]() {
            instance.arena_init();
            return true;
        }();
        (void) initialized;
        return instance;
    }
}

extern "C" {
void *ll_malloc(size_t size) {
    void *ptr = default_arena().get_seg().allocate(size);
    if (!ptr) [[unlikely]] {
        errno = ENOMEM;
    }
    return ptr;
}

void ll_free(void *ptr) {
    (void) default_arena().get_seg().deallocate(ptr);
}

void *ll_calloc(size_t nmemb, size_t size) {
    if (nmemb != 0 && size > std::numeric_limits<size_t>::max() / nmemb) [[unlikely]] {
        errno = ENOMEM;
        return nullptr;
    }
    const size_t total = nmemb * size;
    void *ptr = default_arena().get_seg().allocate(total);
    if (!ptr) [[unlikely]] {
        errno = ENOMEM;
        return nullptr;
    }
    // Custom chunks (> 2048 B) come from fresh MAP_ANONYMOUS mmap and are lazily OS-zeroed.
    if (total > 0 && total <= 2048) {
        std::memset(ptr, 0, total);
    }
    return ptr;
}

void *ll_realloc(void *ptr, size_t new_size) {
    if (ptr == nullptr) [[unlikely]] {
        return ll_malloc(new_size);
    }
    if (new_size == 0) {
        ll_free(ptr);
        return nullptr;
    }

    auto &seg = default_arena().get_seg();
    const size_t old_size = seg.usable_size(ptr);
    if (old_size == 0) {
        errno = EINVAL;
        return nullptr;
    }

    if (new_size <= old_size && (old_size <= 2048 || new_size >= old_size / 2)) {
        return ptr;
    }

    void *new_ptr = ll_malloc(new_size);
    if (!new_ptr) {
        return nullptr;
    }
    std::memcpy(new_ptr, ptr, std::min(old_size, new_size));
    ll_free(ptr);
    return new_ptr;
}

void *ll_aligned_alloc(size_t alignment, size_t size) {
    if (alignment == 0 || !std::has_single_bit(alignment)) [[unlikely]] {
        errno = EINVAL;
        return nullptr;
    }
    void *ptr = default_arena().get_seg().allocate_aligned(alignment, size);
    if (!ptr) [[unlikely]] {
        errno = ENOMEM;
    }
    return ptr;
}

size_t ll_usable_size(const void *ptr) {
    return default_arena().get_seg().usable_size(ptr);
}
}
