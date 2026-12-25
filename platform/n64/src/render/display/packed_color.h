#pragma once
#include <stdint.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>

/* Four independent16-bit lanes, endian-neutral repeated masks. Callers own
 * complete aligned, disjoint canvases; memcpy avoids effective-type aliasing. */
static inline uint64_t ki_pack4_rgba(uint64_t v) {
    return ((v & UINT64_C(0x001f001f001f001f)) << 11) | ((v & UINT64_C(0x03e003e003e003e0)) << 1) |
           ((v & UINT64_C(0x7c007c007c007c00)) >> 9) | UINT64_C(0x0001000100010001);
}

static inline uint64_t ki_pack4_bgr(uint64_t v) {
    return ((v & UINT64_C(0xf800f800f800f800)) >> 11) | ((v & UINT64_C(0x07c007c007c007c0)) >> 1) |
           ((v & UINT64_C(0x003e003e003e003e)) << 9);
}

static inline void ki_pack4_copy(uint16_t *out, const uint16_t *in, unsigned pixels,
                                 unsigned inverse) {
    assert(!(pixels & 3));
    for (unsigned i = 0; i < pixels; i += 4) {
        uint64_t v;
        memcpy(&v, in + i, 8);
        v = inverse ? ki_pack4_bgr(v) : ki_pack4_rgba(v);
        memcpy(out + i, &v, 8);
    }
}
