#pragma once

static inline void ki_large_glow_span(uint16_t *dst, int count, unsigned color) {
    while (count && ((uintptr_t)dst & 7)) {
        *dst = ki_group6_edge_one(color, *dst);
        ++dst;
        --count;
    }
    const uint64_t colors = (uint64_t)color * UINT64_C(0x0001000100010001);
    for (; count >= 4; count -= 4, dst += 4) {
        KiGroup6Quad *quad = (KiGroup6Quad *)dst;
        *quad = ki_group6_add_quad_swap(colors, *quad);
    }
    while (count--) {
        *dst = ki_group6_edge_one(color, *dst);
        ++dst;
    }
}

/* The unity painter advances in pixels. The scaled painter advances in Q12,
 * using the same exclusive right endpoint for mirrored runs. */
static inline __attribute__((always_inline)) void
ki_large_glow_row(uint16_t *dst, const uint8_t *p, const uint8_t *end, const uint16_t colors[32],
                  int column, int step, unsigned shift, int left, int right) {
    while (p < end) {
        column += *p++ * step;
        while (p < end) {
            unsigned code = *p++;
            if (!code) {
                break;
            }
            const unsigned color = colors[code >> 3];
            int count = (code & 7) + 1;
            while (p < end && *p && colors[*p >> 3] == color) {
                count += (*p++ & 7) + 1;
            }
            const int from = column >> shift;
            column += count * step;
            if (!color) {
                continue;
            }
            const int to = column >> shift;
            const int start = step > 0 ? from : to;
            const int stop = step > 0 ? to : from;
            const int clipped_start = start > left ? start : left;
            const int clipped_stop = stop < right ? stop : right;
            if (clipped_start < clipped_stop) {
                ki_large_glow_span(dst + clipped_start, clipped_stop - clipped_start, color);
            }
        }
    }
}

#include "split_fighter_glow.h"

static __attribute__((noinline)) void
ki_large_glow_scaled_rows(uint16_t *pixels, const KiHitEffectVisual *visual, const uint8_t *raw,
                          const uint16_t colors[32], int left, int right, int bottom) {
    const int direction = visual->facing;
    const int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    const int xq = (visual->screen_x_q16 >> 8) * 16 + 2048 - direction * ox * visual->scale_x;
    const int yq = (visual->screen_y_q16 >> 8) * 16 + 2048 + oy * visual->scale_y;
    /* Mirrored runs begin one fixed-point endpoint past the rightmost pixel. */
    const int origin = xq + (direction < 0 ? 4096 : 0);
    const int step = direction * visual->scale_x;
    const int rows = (ki_fx_le16(raw + 6) * visual->scale_y) >> 12;
    int y = yq >> 12;
    int phase = ((yq & 4095) ^ 4095) + 4096;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int i = 0; i < rows && y >= 0; ++i, --y) {
        phase -= 4096;
        if (phase <= 4095) {
            do {
                phase += visual->scale_y;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase <= 4095);
        }
        if (y < bottom) {
            ki_large_glow_row(pixels + y * 320, row, end, colors, origin, step, 12, left, right);
        }
    }
}

/* Large glows can cover tens of thousands of pixels with very dim runs.
 * Omit a zero or single-channel unit contribution, then merge equal runs.
 * All retained colors use the original packed blend and clipping. */
static bool ki_large_fighter_glow_draw(uint16_t *pixels, const KiHitEffectVisual *visual,
                                       const uint8_t *raw, const uint16_t *palette, int left,
                                       int right, int bottom) {
    const int height = ki_fx_le16(raw + 6);
    if (!ki_n64_additive_rect_supported(visual) || ki_fx_le16(raw + 4) < 128 || height < 128) {
        return false;
    }

    uint16_t colors[32];
    for (unsigned i = 0; i < 32; ++i) {
        const unsigned color = palette[i] & 0x7fff;
        colors[i] = color == 1 || color == 32 || color == 1024 ? 0 : color;
    }
    const int lo = left > 0 ? left : 0;
    const int hi = right < 320 ? right : 320;
    const int end_y = bottom < 240 ? bottom : 240;
    if (visual->scale_x != 4096 || visual->scale_y != 4096) {
        ki_large_glow_scaled_rows(pixels, visual, raw, colors, lo, hi, end_y);
        return true;
    }
    if (!coliseum_body_scope &&
        ki_split_fighter_glow(pixels, visual, raw, colors, lo, hi, end_y, effect_slots[0].data,
                              effect_group_capacity)) {
        return true;
    }

    const int direction = visual->facing;
    const int origin = (((visual->screen_x_q16 >> 8) + 128) >> 8) -
                       direction * (int16_t)ki_fx_le16(raw) + (direction < 0);
    int y = (((visual->screen_y_q16 >> 8) + 128) >> 8) + (int16_t)ki_fx_le16(raw + 2);
    const uint8_t *row = raw + 8;
    for (int i = 0; i < height && y >= 0; ++i, --y) {
        const uint8_t *p = row + 1, *end = row + *row;
        row = end;
        if (y < end_y) {
            ki_large_glow_row(pixels + y * 320, p, end, colors, origin, direction, 0, lo, hi);
        }
    }
    return true;
}
