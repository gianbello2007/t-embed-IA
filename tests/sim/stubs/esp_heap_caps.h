#pragma once
#include <cstdint>
#include <cstdlib>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define MALLOC_CAP_INTERNAL 4
#define MALLOC_CAP_DMA 8
inline void* heap_caps_malloc(size_t n, int) { return malloc(n); }
inline void heap_caps_free(void* p) { free(p); }
inline void* heap_caps_realloc(void* p, size_t n, int) { return realloc(p, n); }
inline void* heap_caps_aligned_alloc(size_t a, size_t n, int) { return aligned_alloc(a < 16 ? 16 : a, (n + 15) / 16 * 16); }
inline uint32_t heap_caps_get_free_size(int caps) { return (caps & MALLOC_CAP_SPIRAM) ? 7234 * 1024 : 171 * 1024; }
inline uint32_t heap_caps_get_minimum_free_size(int) { return 138 * 1024; }
inline uint32_t heap_caps_get_largest_free_block(int) { return 96 * 1024; }
inline uint32_t heap_caps_get_total_size(int) { return 320 * 1024; }
