#pragma once

/* Glacius's large Shockwave glow uses repeated palette colors, including
 * different indices with the same value. Merge adjacent runs before clipping
 * and blend four pixels at a time when the destination is aligned. */
static inline void ki_glacius_glow_span(uint16_t *dst, unsigned count, unsigned color) {
    if ((uintptr_t)dst & 2) {
        *dst = ki_group6_edge_one(color, *dst);
        ++dst;
        --count;
    }
    const uint32_t pair_color = color * 0x10001u;
    if (((uintptr_t)dst & 4) && count >= 2) {
        KiAdditivePair *pair = (KiAdditivePair *)dst;
        *pair = ki_group6_edge_pair(pair_color, *pair);
        dst += 2;
        count -= 2;
    }
    const uint64_t quad_color = (uint64_t)pair_color << 32 | pair_color;
    for (; count >= 4; dst += 4, count -= 4) {
        KiGroup6Quad *quad = (KiGroup6Quad *)dst;
        *quad = ki_group6_add_quad_swap(quad_color, *quad);
    }
    if (count >= 2) {
        KiAdditivePair *pair = (KiAdditivePair *)dst;
        *pair = ki_group6_edge_pair(pair_color, *pair);
        dst += 2;
        count -= 2;
    }
    if (count) {
        *dst = ki_group6_edge_one(color, *dst);
    }
}

static __attribute__((noinline)) void
ki_glacius_glow_draw(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                     const uint16_t *palette, int left, int right, int bottom) {
    uint16_t colors[32];
    for (unsigned i = 0; i < 32; ++i) {
        colors[i] = palette[i] & 0x7fff;
    }
    const int lo = left > 0 ? left : 0;
    const int hi = right < 320 ? right : 320;
    const int max_y = bottom < 240 ? bottom : 240;
    const int direction = v->facing;
    const int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    const int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - direction * ox * v->scale_x;
    const int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    /* For a mirrored run the right endpoint is exclusive. */
    const int origin = xq + (direction < 0 ? 4096 : 0);
    const int step = direction * v->scale_x;
    const int rows = ki_fx_le16(raw + 6) * v->scale_y >> 12;
    int y = yq >> 12, phase = ((yq & 4095) ^ 4095) + 4096;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int i = 0; i < rows && y >= 0; ++i, --y) {
        phase -= 4096;
        while (phase <= 4095) {
            phase += v->scale_y;
            row = next + 1;
            end = next + *next;
            next = end;
        }
        if (y >= max_y) {
            continue;
        }
        uint16_t *dst = pixels + y * 320;
        int column = origin;
        for (const uint8_t *p = row; p < end;) {
            column += *p++ * step;
            while (p < end) {
                const unsigned code = *p++;
                if (!code) {
                    break;
                }
                const unsigned color = colors[code >> 3];
                int count = (code & 7) + 1;
                while (p < end && *p && colors[*p >> 3] == color) {
                    count += (*p++ & 7) + 1;
                }
                const int from = column >> 12;
                column += count * step;
                const int to = column >> 12;
                const int first = direction > 0 ? from : to;
                const int last = direction > 0 ? to : from;
                const int clipped_first = first > lo ? first : lo;
                const int clipped_last = last < hi ? last : hi;
                if (clipped_first < clipped_last) {
                    ki_glacius_glow_span(dst + clipped_first, clipped_last - clipped_first, color);
                }
            }
        }
    }
}
