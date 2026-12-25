#pragma once
#include <stdbool.h>
#include "core/effects/hit_effects_render.h"
#include "platform/n64/src/render/display/packed_color.h"

/* The two wide glows use the arcade's four-lane packed addition, including
 * cross-lane carries. Convert only their covered pixels, not the whole frame. */
static void chicago_rooftop_packed_rgba(uint16_t *pixels, const uint8_t *source, int center,
                                        int y) {
    int left = center - 160, height = 51, width = 320;
    if (y + height <= 0 || left >= 320 || left + width <= 0 || y > 239 - height) {
        return;
    }
    if (y < 0) {
        height += y;
        source += (size_t)(-y) * 640;
        y = 0;
    }
    int aligned = left & ~3;
    if (aligned < 0) {
        width += aligned;
        source += (size_t)(-aligned) * 2;
        aligned = 0;
    }
    if (aligned + width > 320) {
        width = 320 - aligned;
    }
    for (int row = 0; row < height; ++row) {
        const uint8_t *src = source + (size_t)row * 640;
        for (unsigned group = 0; group < (unsigned)width / 4; ++group) {
            const uint8_t *bytes = src + group * 8;
            uint64_t native;
            memcpy(&native, bytes, 8);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
            native = ((native & UINT64_C(0x00ff00ff00ff00ff)) << 8) |
                     ((native >> 8) & UINT64_C(0x00ff00ff00ff00ff));
#endif
            if (!native) {
                continue;
            }
            if (!(native & UINT64_C(0x8000800080008000))) {
                uint16_t *p = pixels + (y + row) * 320 + aligned + group * 4;
                uint64_t dest;
                memcpy(&dest, p, 8);
                dest = ki_pack4_bgr(dest);
                uint64_t sum = dest + native,
                         carry = (dest ^ native ^ sum) & UINT64_C(0x8420842084208420);
                uint64_t result = ki_pack4_rgba((sum - carry) | (carry - (carry >> 5)));
                memcpy(p, &result, 8);
                continue;
            }
            /* Bit15 source values can carry into the next original lane.
             * Keep the explicitly ordered path for that uncommon case. */
            uint64_t color = (uint64_t)ki_fx_le16(bytes) | (uint64_t)ki_fx_le16(bytes + 2) << 16 |
                             (uint64_t)ki_fx_le16(bytes + 4) << 32 |
                             (uint64_t)ki_fx_le16(bytes + 6) << 48;
            if (!color) {
                continue;
            }
            uint16_t *p = pixels + (y + row) * 320 + aligned + group * 4;
            uint64_t dest = (uint64_t)ki_fx_bgr(p[0]) | (uint64_t)ki_fx_bgr(p[1]) << 16 |
                            (uint64_t)ki_fx_bgr(p[2]) << 32 | (uint64_t)ki_fx_bgr(p[3]) << 48;
            uint64_t sum = dest + color,
                     carry = (dest ^ color ^ sum) & UINT64_C(0x8420842084208420);
            uint64_t result = (sum - carry) | (carry - (carry >> 5));
            for (unsigned lane = 0; lane < 4; ++lane) {
                p[lane] = ki_fx_rgba(result >> (lane * 16));
            }
        }
    }
}

static int chicago_rooftop_overlay_rgba(uint16_t *pixels, const KiProjectedScreen7Asset *a,
                                        const KiProjectedScreen7 *s, unsigned object) {
    if (object >= 8 || s->draw_frame[object] < 0 || s->draw_frame[object] >= 2) {
        return 0;
    }
    if (s->delay[object]) {
        return 1;
    }
    if (object >= 6) {
        unsigned phase = (unsigned)s->center[object] & 3;
        chicago_rooftop_packed_rgba(pixels, a->source->bundle + a->overlay[phase],
                                    s->center[object], s->y[object]);
        return 1;
    }
    static const unsigned body[6] = {0, 1, 2, 0, 0, 0}, glow[6] = {3, 4, 5, 3, 3, 3};
    static const uint16_t red[32] = {0,  3,  4,  8,  10, 12, 14, 16, 18, 20, 22,
                                     24, 26, 28, 29, 30, 31, 31, 31, 31, 31, 31,
                                     31, 31, 31, 31, 31, 31, 31, 31, 31, 31};
    KiHitEffectVisual v = {s->center[object] * 65536, s->y[object] * 65536, 4096, 4096, 1, 0};
    unsigned frame = (unsigned)s->draw_frame[object];
    ki_hit_effect_draw_raw(pixels, &v, a->source->bundle + a->frame[body[object]][frame],
                           a->palette);
    v.additive = 1;
    ki_hit_effect_draw_raw(pixels, &v, a->source->bundle + a->frame[glow[object]][frame], red);
    return 1;
}
