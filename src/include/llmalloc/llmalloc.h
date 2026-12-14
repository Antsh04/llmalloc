#ifndef LLMALLOC_PUBLIC_LLMALLOC_H
#define LLMALLOC_PUBLIC_LLMALLOC_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

void *ll_malloc(size_t size);
void ll_free(void *ptr);
void *ll_calloc(size_t nmemb, size_t size);
void *ll_realloc(void *ptr, size_t new_size);
void *ll_aligned_alloc(size_t alignment, size_t size);
size_t ll_usable_size(const void *ptr);

#ifdef __cplusplus
}
#endif

#endif //LLMALLOC_PUBLIC_LLMALLOC_H
