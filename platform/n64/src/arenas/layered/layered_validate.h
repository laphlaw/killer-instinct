#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>

/* Every source halfword retains the original bit15 gate. memcpy permits the
 * original uint16_t alignment/alias contract on either host byte order. */
static inline int ki_n64_bgr15_valid(const uint16_t *p, size_t words) {
    uint64_t bits = 0;
    size_t i = 0;
    for (; words - i >= 4; i += 4) {
        uint64_t v;
        memcpy(&v, p + i, sizeof v);
        bits |= v;
    }
    if (bits & UINT64_C(0x8000800080008000)) {
        return 0;
    }
    for (; i < words; ++i) {
        if (p[i] & 0x8000) {
            return 0;
        }
    }
    return 1;
}
