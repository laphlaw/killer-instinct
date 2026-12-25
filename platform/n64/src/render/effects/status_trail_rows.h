#pragma once
#include "projectile_impact_draw.h"

/* Align the expanded row with the framebuffer so that four colors and their
 * four destinations can be loaded together, including after left clipping. */
static void blend_trail_span(uint16_t *dst, const uint16_t *colors, unsigned count) {
    while (count && ((uintptr_t)dst & 7)) {
        *dst = ki_scaled_add_one(*colors++, *dst);
        ++dst;
        --count;
    }
    while (count >= 4) {
        KiGroup6Quad *quad = (KiGroup6Quad *)dst;
        *quad = ki_group6_add_quad_swap(*(const KiGroup6Quad *)colors, *quad);
        colors += 4;
        dst += 4;
        count -= 4;
    }
    while (count--) {
        *dst = ki_scaled_add_one(*colors++, *dst);
        ++dst;
    }
}

/* The Group 10 frames have bounded runs within their declared width. Scale
 * each source span once and reuse it for each row that the arcade DDA repeats. */
static __attribute__((noinline)) bool draw_trail_rows(uint16_t *pixels, const KiHitEffectVisual *v,
                                                      const uint8_t *raw, const uint16_t *palette) {
    enum { max_width = 41 };

    const unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    if (!v->additive || KI_FX_BGR_SURFACE || KI_FX_BGR15_SURFACE || ki_feedback_region_mode ||
        v->facing != 1 || v->scale_x <= 0 || v->scale_x > 8192 || v->scale_y <= 0 ||
        v->scale_y > 16384 || width > max_width || ((uintptr_t)pixels & 7)) {
        return false;
    }
    const int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - (int16_t)ki_fx_le16(raw) * v->scale_x;
    const int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + (int16_t)ki_fx_le16(raw + 2) * v->scale_y;
    const int x = xq >> 12;
    int y = yq >> 12;
    int remaining = (height * v->scale_y) >> 12;
    const int scaled_width = ((xq & 4095) + width * v->scale_x) >> 12;
    if (y < 0 || y - remaining >= 239 || x >= 320 || x + scaled_width <= 0) {
        return true;
    }

    uint8_t column[max_width + 1];
    int phase = xq & 4095;
    for (unsigned i = 0; i <= width; ++i, phase += v->scale_x) {
        column[i] = phase >> 12;
    }
    _Alignas(8) uint16_t row_colors[max_width * 2 + 4];
    uint16_t *colors = row_colors + (x & 3);
    const uint8_t *next = raw + 8;
    int vertical = (yq & 4095) ^ 4095;
    for (unsigned i = 0; i < height && remaining && y >= 0; ++i) {
        const uint8_t *run = next + 1;
        next += *next;
        vertical += v->scale_y;
        int rows = vertical >> 12;
        vertical &= 4095;
        if (rows > remaining) {
            rows = remaining;
        }
        remaining -= rows;
        int top = y - rows + 1, bottom = y;
        y -= rows;
        if (bottom > 239) {
            bottom = 239;
        }
        if (top < 0) {
            top = 0;
        }
        if (top > bottom) {
            continue;
        }

        unsigned source_x = 0;
        while (run < next) {
            source_x += *run++;
            int first = column[source_x], past = first;
            while (run < next) {
                unsigned code = *run++;
                if (!code) {
                    break;
                }
                source_x += (code & 7) + 1;
                const int end = column[source_x];
                const uint16_t color = palette[code >> 3] & 0x7fff;
                while (past < end) {
                    colors[past++] = color;
                }
            }
            if (x + first < 0) {
                first = -x;
            }
            if (x + past > 320) {
                past = 320 - x;
            }
            if (first >= past) {
                continue;
            }
            for (int line = top; line <= bottom; ++line) {
                blend_trail_span(pixels + line * 320 + (x + first), colors + first, past - first);
            }
        }
    }
    return true;
}
