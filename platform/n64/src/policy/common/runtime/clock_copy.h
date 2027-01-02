#pragma once
#include "platform/n64/src/render/display/pitched_copy.h"
#include <string.h>

static inline void ki_clock_copy(void *dst, const void *src, size_t first, size_t after,
                                 size_t bytes) {
    if (!ki_n64_copy_state(dst, src, first, after, bytes)) {
        memcpy(dst, src, first);
        memcpy((char *)dst + after, (const char *)src + after, bytes - after);
    }
}
