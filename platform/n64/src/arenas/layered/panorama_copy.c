/* N64-only exact replacement of projected screen6/8 panorama row copies.
 * Wrap once per row and swap LE16 source bytes in four-pixel chunks. */
#include "runtime/projected_draw.h"
#include "core/stages.h"
#include <stdint.h>
#include <string.h>

static void copy_le(uint16_t *out, const uint8_t *in, unsigned pixels) {
    unsigned i = 0;
    for (; pixels - i >= 4; i += 4) {
        uint64_t v;
        memcpy(&v, in + i * 2, 8);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        v = ((v & UINT64_C(0x00ff00ff00ff00ff)) << 8) | ((v >> 8) & UINT64_C(0x00ff00ff00ff00ff));
#endif
        memcpy(out + i, &v, 8);
    }
    for (; i < pixels; ++i) {
        out[i] = (uint16_t)(in[i * 2] | (unsigned)in[i * 2 + 1] << 8);
    }
}

static void row(uint16_t *out, const uint8_t *in, unsigned pan) {
    unsigned first = 960 - pan;
    if (first > 320) {
        first = 320;
    }
    copy_le(out, in + pan * 2, first);
    if (first < 320) {
        copy_le(out + first, in, 320 - first);
    }
}

int __wrap_ki_projected_screen8_background(uint16_t *p, const KiProjectedScreen8Asset *a,
                                           const KiProjectedScreen8 *s) {
    if (!p || !a || !a->source || !s || a->source->original_stage != KI1_STAGE_DESERT_ROOFTOP) {
        return 0;
    }
    int top = 8 + s->vertical_shift, pan = s->pan % 960;
    if (pan < 0) {
        pan += 960;
    }
    if (top > 0) {
        memset(p, 0, (top >= 240 ? 239u : (unsigned)top) * 640);
    }
    for (int y = top < 0 ? 0 : top; y < 240 && y < top + 240; ++y) {
        row(p + y * 320, a->source->bundle + a->background + (size_t)(y - top) * 964 * 2, pan);
    }
    int solid = 240 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        for (unsigned x = 0; x < 320; ++x) {
            p[y * 320 + x] = 32;
        }
    }
    return 1;
}

int __wrap_ki_projected_screen6_background(uint16_t *p, const KiProjectedScreen6Asset *a,
                                           const KiProjectedScreen6 *s) {
    if (!p || !a || !a->source || !s || a->source->original_stage != KI1_STAGE_CASTLE_ROOFTOP) {
        return 0;
    }
    const int top[2] = {0, 100}, height[2] = {100, 104};
    const unsigned offset[2] = {0, 192800};
    int first = s->vertical_shift;
    if (first > 0) {
        memset(p, 0, (first >= 240 ? 239u : (unsigned)first) * 640);
    }
    for (unsigned i = 0; i < 2; ++i) {
        int start = top[i] + s->vertical_shift, pan = s->pan[i] % 960;
        if (pan < 0) {
            pan += 960;
        }
        for (int y = start < 0 ? 0 : start; y < 240 && y < start + height[i]; ++y) {
            row(p + y * 320,
                a->source->bundle + a->background + offset[i] + (size_t)(y - start) * 964 * 2, pan);
        }
    }
    int solid = 204 + s->vertical_shift;
    if (solid < 0) {
        solid = 0;
    }
    for (int y = solid; y < 240; ++y) {
        memset(p + y * 320, 0, 640);
    }
    return 1;
}
