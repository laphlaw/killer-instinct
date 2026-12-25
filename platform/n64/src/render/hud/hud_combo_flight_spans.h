#pragma once

typedef struct {
    int16_t ox, oy;
    uint16_t width, height;
    const uint16_t *rows;
    const uint16_t *spans;
} KiFlyingGlyphSpans;

#include "reactor_hud_spans_data.h"

/* Source endpoints are scaled once per draw. Keep all palette and blend
 * decisions in the existing exact RGBA5551 painter. */
static void combo_flight_draw_span_rows(uint16_t *pixels, unsigned id, const KiHitEffectVisual *v,
                                        const uint16_t *palette, unsigned row_limit) {
    const KiFlyingGlyphSpans *s = &hud_atlas[id];
    uint16_t xmap[321];
    uint32_t colors[32];
    ++ki_cpu_render_counts_raw[4];
    for (unsigned i = 0; i < 32; ++i) {
        colors[i] = (palette[i] & 0x7fff) * 0x10001u;
    }
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - s->ox * v->scale_x;
    for (unsigned source = 0; source <= s->width; ++source, xq += v->scale_x) {
        int x = xq >> 12;
        xmap[source] = (unsigned)x <= 320 ? x : x < 0 ? 0 : 320;
    }
    const int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + s->oy * v->scale_y;
    int y = yq >> 12, phase_y = ((yq & 4095) ^ 4095) + 4096, source_row = -1;
    const int rows = s->height * v->scale_y >> 12;
    for (int out = 0; out < rows; ++out, --y) {
        phase_y -= 4096;
        while (phase_y <= 4095) {
            phase_y += v->scale_y;
            ++source_row;
        }
        if ((unsigned)y >= row_limit) {
            continue;
        }
        const uint16_t *p = s->spans + s->rows[source_row];
        const uint16_t *end = s->spans + s->rows[source_row + 1];
        uint16_t *dst = pixels + y * 320;
        unsigned source_x = 0;
        for (; p < end; ++p) {
            const unsigned token = *p;
            const unsigned color = token & 31;
            unsigned length = token >> 9;
            if (length) {
                source_x += (token >> 5) & 15;
            } else {
                const unsigned ext = *++p;
                source_x += (ext >> 8) | ((token & 32) << 3);
                length = (ext & 255) | ((token & 64) << 2);
            }
            int left = xmap[source_x];
            source_x += length;
            int right = xmap[source_x];
            if (left >= right) {
                continue;
            }
            unsigned packed = colors[color], c = packed & 0x7fff;
            if (c == 32) {
                if (left & 1) {
                    dst[left] = hud_green_one(dst[left]);
                    ++left;
                }
                for (; left + 1 < right; left += 2) {
                    HudAliasPair *pair = (HudAliasPair *)(dst + left);
                    *pair = hud_green_two(*pair);
                }
                if (left < right) {
                    dst[left] = hud_green_one(dst[left]);
                }
            } else {
                if (left & 1) {
                    dst[left] = hud_add_one(c, dst[left]);
                    ++left;
                }
                for (; left + 1 < right; left += 2) {
                    HudAliasPair *pair = (HudAliasPair *)(dst + left);
                    *pair = hud_add_prepacked(packed, *pair);
                }
                if (left < right) {
                    dst[left] = hud_add_one(c, dst[left]);
                }
            }
        }
    }
}

static void combo_flight_draw_spans(uint16_t *pixels, unsigned glyph, const KiHitEffectVisual *v,
                                    const uint16_t *palette) {
    combo_flight_draw_span_rows(pixels, glyph, v, palette, 240);
}
