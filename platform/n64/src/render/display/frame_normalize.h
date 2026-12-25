#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Original scalar bit15 mask, four independent lanes on aligned buffers.
 * memcpy retains effective-type rules; no byte-order dependency or new owner. */
static inline void ki_n64_normalize_bgr15_cpu(uint16_t *p, size_t words) {
    if (!((uintptr_t)p & 7)) {
        uint8_t *q = __builtin_assume_aligned(p, 8);
        size_t i = 0;
        for (; words - i >= 4; i += 4) {
            uint64_t v;
            memcpy(&v, q + i * 2, 8);
            v &= UINT64_C(0x7fff7fff7fff7fff);
            memcpy(q + i * 2, &v, 8);
        }
        for (; i < words; ++i) {
            p[i] &= 0x7fff;
        }
    } else {
        for (size_t i = 0; i < words; ++i) {
            p[i] &= 0x7fff;
        }
    }
}
