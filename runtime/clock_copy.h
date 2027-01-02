#pragma once
#include <string.h>

/* The trial and live state are disjoint. Both must be usable immediately
 * after this call. */
static inline void ki_clock_copy(void *dst, const void *src, size_t first, size_t after,
                                 size_t bytes) {
    memcpy(dst, src, first);
    memcpy((char *)dst + after, (const char *)src + after, bytes - after);
}
