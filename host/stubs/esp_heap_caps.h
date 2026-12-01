#pragma once
#include <stdlib.h>

#define MALLOC_CAP_DMA      (1 << 3)
#define MALLOC_CAP_8BIT     (1 << 2)
#define MALLOC_CAP_32BIT    (1 << 1)
#define MALLOC_CAP_INTERNAL (1 << 11)
#define MALLOC_CAP_SPIRAM   (1 << 10)
#define MALLOC_CAP_DEFAULT  (1 << 12)

static inline void *heap_caps_malloc(size_t size, unsigned caps) { (void)caps; return malloc(size); }
static inline void *heap_caps_calloc(size_t n, size_t size, unsigned caps) { (void)caps; return calloc(n, size); }
static inline void *heap_caps_realloc(void *p, size_t size, unsigned caps) { (void)caps; return realloc(p, size); }
static inline void *heap_caps_aligned_alloc(size_t alignment, size_t size, unsigned caps) { (void)caps; return aligned_alloc(alignment, (size + alignment - 1) / alignment * alignment); }
static inline void heap_caps_free(void *p) { free(p); }
#ifdef DGX_HOST_WINDOW
/* the memory left as the limits of the window have it: host/window/host_screen.c */
#include <stdint.h>
size_t heap_caps_get_free_size(uint32_t caps);
size_t heap_caps_get_minimum_free_size(uint32_t caps);
size_t heap_caps_get_largest_free_block(uint32_t caps);
#else
static inline size_t heap_caps_get_free_size(unsigned caps) { (void)caps; return (size_t)1 << 30; }
static inline size_t heap_caps_get_largest_free_block(unsigned caps) { (void)caps; return (size_t)1 << 30; }
#endif
