/* Draws a fighter's additive effect group (Fulgore's glow, for example),
 * added onto the frame before the body sprite. */

#ifndef KI_GLOW_DRAW_H
#define KI_GLOW_DRAW_H
#include "shadow_draw.h"

static inline unsigned ki_glow_le32(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static inline unsigned ki_glow_add(unsigned s, unsigned d) {
    /* Original packed BGR add (1193c–11954), including channel carries. */
    unsigned sum = s + d, carry = ((s ^ d) ^ sum) & 0x8420;
    return (sum | (carry - (carry >> 5))) & (KI_SHADOW_BGR_SURFACE ? 0xffffu : 0x7fffu);
}

/* Original Fulgore additive effect group precedes the regular body sprite.
 * Palette is host-order BGR555; group bytes preserve original LE encoding. */
static inline void ki_glow_draw_group(uint16_t *pixels, const KiFighter *fighter, unsigned frame,
                                      const uint8_t *group, const uint16_t *palette) {
    if (!group) {
        return;
    }
    unsigned count = group[2];
    if (frame < 1) {
        frame = 1;
    }
    if (frame > count) {
        frame = count;
    }
    unsigned size = ki_glow_le32(group + 4), off = ki_glow_le32(group + 4 + frame * 4);
    while (off == size && frame > 1) {
        off = ki_glow_le32(group + 4 + (--frame) * 4);
    }
    const uint8_t *p = group + off;
    int ox = (int16_t)ki_shadow_le16(p), oy = (int16_t)ki_shadow_le16(p + 2),
        height = ki_shadow_le16(p + 6);
    int d = fighter->facing;
    int sx = (((int32_t)(fighter->screen_x * 65536.0f) >> 8) + 128) >> 8;
    int sy = (((int32_t)(fighter->screen_y * 65536.0f) >> 8) + 128) >> 8;
    int x0 = sx - d * ox, y0 = sy + oy;
    p += 8;
    for (int row = 0; row < height; ++row) {
        const uint8_t *end = p + *p;
        ++p;
        int x = x0, y = y0 - row;
        while (p < end) {
            x += d * (*p++);
            while (p < end) {
                unsigned code = *p++;
                if (!code) {
                    break;
                }
                unsigned run = (code & 7) + 1, color = palette[code >> 3];
                for (unsigned j = 0; j < run; ++j) {
                    if ((unsigned)x < 320 && (unsigned)y < 240) {
                        uint16_t *dst = &pixels[y * 320 + x];
                        *dst = ki_shadow_rgba(ki_glow_add(color, ki_shadow_bgr(*dst)));
                    }
                    x += d;
                }
            }
        }
    }
}

static inline void ki_glow_draw(uint16_t *pixels, const KiFighter *fighter, unsigned frame,
                                const uint8_t *blob) {
    if (blob) {
        ki_glow_draw_group(pixels, fighter, frame, blob + 64, (const uint16_t *)blob);
    }
}
#endif
