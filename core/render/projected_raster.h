/* Triangle rasterizers for the projected stage backgrounds: palette-shaded,
 * solid and edge-smoothed, with the arcade's fixed-point arithmetic. */

#ifndef KI_PROJECTED_RASTER_H
#define KI_PROJECTED_RASTER_H
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#include "core/platform_policy.h"
#include "core/render_rows.h"

/* 1beb0/1c09c/1c31c..1c8fc: palette-shaded triangles. x/y are signed integer
 * screen coordinates; shade is a palette index. Edges use 16 fractional
 * bits, shades 20, and signed division truncates. Output is the arcade's
 * color words; conversion for the platform is separate. */
typedef struct {
    int32_t x, y, shade;
} KiShadedVertex;

static inline int32_t ki_raster_add(int32_t a, int32_t b) {
    return (int32_t)((uint32_t)a + (uint32_t)b);
}

static inline int32_t ki_raster_sub(int32_t a, int32_t b) {
    return (int32_t)((uint32_t)a - (uint32_t)b);
}

static inline int32_t ki_raster_shift(int32_t a, unsigned n) {
    return (int32_t)((uint32_t)a << n);
}

static inline int32_t ki_raster_mul(int32_t a, int32_t b) {
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

static inline int32_t ki_raster_div(int32_t a, int32_t b) {
    if (a == INT32_MIN && b == -1) {
        return INT32_MIN;
    }
    return a / b;
}

static inline unsigned ki_raster_clip(KiShadedVertex v) {
    return (v.x < 0 ? 8u : v.x >= 320 ? 4u : 0u) | (v.y < 0 ? 2u : v.y >= 240 ? 1u : 0u);
}

static inline int ki_raster_palette_span(uint16_t *pixels, const uint16_t *palette, size_t colors,
                                         int first, int32_t value, int32_t delta, int left,
                                         int right, bool reverse, unsigned *writes) {
    const int count = right - left + 1;
    if (count <= 0) {
        return 1;
    }
    const int64_t last = (int64_t)value + (int64_t)delta * (count - 1);
    const int x = reverse ? right : left;
    const int step = reverse ? -1 : 1;

    /* With no signed wrap, endpoints bound every interpolated shade.
     * Otherwise use the original per-pixel checks and partial writes. */
    if (last >= INT32_MIN && last <= INT32_MAX) {
        const int64_t lo = ((delta < 0 ? last : value) >> 20) - first;
        const int64_t hi = ((delta < 0 ? value : last) >> 20) - first;
        if (lo >= 0 && (uint64_t)hi < colors) {
            for (int i = 0; i < count; ++i) {
                pixels[x + step * i] = palette[(size_t)((int64_t)(value >> 20) - first)];
                value = ki_raster_add(value, delta);
            }
            if (writes) {
                *writes += (unsigned)count;
            }
            return 1;
        }
    }
    for (int i = 0; i < count; ++i) {
        const int64_t index = (int64_t)(value >> 20) - first;
        if (index < 0 || (uint64_t)index >= colors) {
            return 0;
        }
        pixels[x + step * i] = palette[(size_t)index];
        if (writes) {
            ++*writes;
        }
        value = ki_raster_add(value, delta);
    }
    return 1;
}

static inline int ki_raster_palette_span_plain(uint16_t *pixels, const uint16_t *palette,
                                               size_t colors, int first, int32_t value,
                                               int32_t delta, int left, int right, bool reverse,
                                               unsigned *writes) {
    for (int x = reverse ? right : left; reverse ? x >= left : x <= right; x += reverse ? -1 : 1) {
        int index = value >> 20;
        if (index < first || (size_t)(index - first) >= colors) {
            return 0;
        }
        pixels[x] = palette[index - first];
        if (writes) {
            ++*writes;
        }
        value = ki_raster_add(value, delta);
    }
    return 1;
}

static inline int ki_raster_shaded_rows(uint16_t *pixels, const uint16_t *palette, size_t colors,
                                        int first, int32_t *long_x, int32_t *short_x,
                                        int32_t *shade, int32_t long_dx, int32_t short_dx,
                                        int32_t shade_dy, int32_t shade_dx, int y, int end,
                                        int reverse, unsigned *writes) {
    if (end > 239) {
        end = 239;
    }
    if (ki_feedback_region_mode == 1) {
        if (y <= end) {
            uint32_t count = (uint32_t)end - (uint32_t)y + 1;
            *long_x = (int32_t)((uint32_t)*long_x + count * (uint32_t)long_dx);
            *short_x = (int32_t)((uint32_t)*short_x + count * (uint32_t)short_dx);
            *shade = (int32_t)((uint32_t)*shade + count * (uint32_t)shade_dy);
        }
        return 1;
    }
    for (; y <= end; ++y) {
        int left = (reverse ? *short_x : *long_x) >> 16,
            right = (reverse ? *long_x : *short_x) >> 16;
        if (y >= 0 && left <= 319 && right >= 0 && ki_feedback_region_row(y)) {
            int32_t value = *shade;
            if (reverse) {
                if (right > 319) {
                    value = ki_raster_add(value, ki_raster_mul(right - 319, shade_dx));
                    right = 319;
                }
                if (left < 0) {
                    left = 0;
                }
            } else {
                if (left < 0) {
                    value = ki_raster_add(value, ki_raster_mul(-left, shade_dx));
                    left = 0;
                }
                if (right > 319) {
                    right = 319;
                }
            }
            if (!(KI_FAST_PALETTE_SPANS
                      ? ki_raster_palette_span(pixels + y * 320, palette, colors, first, value,
                                               shade_dx, left, right, reverse, writes)
                      : ki_raster_palette_span_plain(pixels + y * 320, palette, colors, first,
                                                     value, shade_dx, left, right, reverse,
                                                     writes))) {
                return 0;
            }
        }
        *long_x = ki_raster_add(*long_x, long_dx);
        *short_x = ki_raster_add(*short_x, short_dx);
        *shade = ki_raster_add(*shade, shade_dy);
    }
    return 1;
}

static inline int ki_projected_shaded_triangle_range(uint16_t pixels[76800],
                                                     const uint16_t *palette, size_t colors,
                                                     int first, KiShadedVertex a, KiShadedVertex b,
                                                     KiShadedVertex c, unsigned *writes) {
    if (!pixels || !palette || !colors) {
        return 0;
    }
    /* PLAN has no fill outputs or scanline state escaping this API. */
    if (ki_feedback_region_mode == 1) {
        return 1;
    }
    if (ki_raster_clip(a) & ki_raster_clip(b) & ki_raster_clip(c)) {
        return 1;
    }
    KiShadedVertex temp;
    /* Source swaps equal heights too; retain vertex/shade association. */
    if (a.y >= b.y) {
        temp = a;
        a = b;
        b = temp;
    }
    if (b.y >= c.y) {
        temp = b;
        b = c;
        c = temp;
    }
    if (a.y >= b.y) {
        temp = a;
        a = b;
        b = temp;
    }
    if (a.y == c.y) {
        return 1; /* 1c6b8 advances the pointers but stores no pixels. */
    }
    int32_t long_dx, short_dx, shade_dy, shade_dx = 0;
    int32_t long_x = ki_raster_add(ki_raster_shift(a.x, 16), 32768), short_x = long_x;
    int32_t shade = ki_raster_shift(a.shade, 20);
    if (b.y == c.y) {
        if (b.x < c.x) {
            temp = b;
            b = c;
            c = temp;
        }
        int dy = b.y - a.y, span = b.x - c.x;
        long_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, a.x), 16), dy);
        short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(b.x, a.x), 16), dy);
        if (span) {
            shade_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(b.shade, c.shade), 20), span);
        }
        shade_dy = ki_raster_div(ki_raster_shift(ki_raster_sub(c.shade, a.shade), 20), dy);
        return ki_raster_shaded_rows(pixels, palette, colors, first, &long_x, &short_x, &shade,
                                     long_dx, short_dx, shade_dy, shade_dx, a.y, b.y, 0, writes);
    }
    if (a.y == b.y) {
        if (b.x < a.x) {
            temp = a;
            a = b;
            b = temp;
        }
        int dy = c.y - a.y, span = b.x - a.x;
        long_x = ki_raster_add(ki_raster_shift(a.x, 16), 32768);
        short_x = ki_raster_add(ki_raster_shift(b.x, 16), 32768);
        shade = ki_raster_shift(a.shade, 20);
        long_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, a.x), 16), dy);
        short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, b.x), 16), dy);
        if (span) {
            shade_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(b.shade, a.shade), 20), span);
        }
        shade_dy = ki_raster_div(ki_raster_shift(ki_raster_sub(c.shade, a.shade), 20), dy);
        return ki_raster_shaded_rows(pixels, palette, colors, first, &long_x, &short_x, &shade,
                                     long_dx, short_dx, shade_dy, shade_dx, a.y, c.y, 0, writes);
    }
    int dy = c.y - a.y, upper = b.y - a.y;
    long_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, a.x), 16), dy);
    short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(b.x, a.x), 16), upper);
    shade_dy = ki_raster_div(ki_raster_shift(ki_raster_sub(c.shade, a.shade), 20), dy);
    int32_t middle_shade = ki_raster_add(shade, ki_raster_mul(shade_dy, upper));
    int span = (ki_raster_mul(long_dx, upper) >> 16) - (ki_raster_mul(short_dx, upper) >> 16);
    if (span < 0) {
        span = -span;
    }
    if (span) {
        shade_dx = ki_raster_div(ki_raster_sub(ki_raster_shift(b.shade, 20), middle_shade), span);
    }
    int reverse = long_dx >= short_dx;
    if (!ki_raster_shaded_rows(pixels, palette, colors, first, &long_x, &short_x, &shade, long_dx,
                               short_dx, shade_dy, shade_dx, a.y, b.y, reverse, writes)) {
        return 0;
    }
    if (b.y >= 239) {
        return 1;
    }
    /* Original lower half starts one row below middle; long edge and shade
     * retain the upper pass's updates. Rebuild only the short edge. */
    short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, b.x), 16), c.y - b.y);
    short_x = ki_raster_add(ki_raster_add(ki_raster_shift(b.x, 16), 32768), short_dx);
    return ki_raster_shaded_rows(pixels, palette, colors, first, &long_x, &short_x, &shade, long_dx,
                                 short_dx, shade_dy, shade_dx, b.y + 1, c.y, reverse, writes);
}

/* Existing callers retain the exact checked zero-based palette contract. */
static inline int ki_projected_shaded_triangle(uint16_t pixels[76800], const uint16_t *palette,
                                               size_t colors, KiShadedVertex a, KiShadedVertex b,
                                               KiShadedVertex c, unsigned *writes) {
    return ki_projected_shaded_triangle_range(pixels, palette, colors, 0, a, b, c, writes);
}

/* 1a280: opaque solid fill, with the same sorted 16.16 scan edges as the
 * shaded fill, but its all-horizontal path at 1a978 draws the inclusive
 * span. The darkening entries for negative colors (1a324/1a3c8) are not
 * here. */
static inline int ki_projected_solid_triangle(uint16_t pixels[76800], uint16_t color,
                                              KiShadedVertex a, KiShadedVertex b, KiShadedVertex c,
                                              unsigned *writes) {
    if (!pixels) {
        return 0;
    }
    /* PLAN has no fill outputs or scanline state escaping this API. */
    if (ki_feedback_region_mode == 1) {
        return 1;
    }
    if (ki_raster_clip(a) & ki_raster_clip(b) & ki_raster_clip(c)) {
        return 1;
    }
    if (a.y == b.y && b.y == c.y) {
        int left = a.x, right = a.x;
        if (b.x < left) {
            left = b.x;
        }
        if (c.x < left) {
            left = c.x;
        }
        if (b.x > right) {
            right = b.x;
        }
        if (c.x > right) {
            right = c.x;
        }
        if (left < 0) {
            left = 0;
        }
        if (right > 319) {
            right = 319;
        }
        if (ki_feedback_region_row(a.y)) {
            for (int x = left; x <= right; ++x) {
                pixels[a.y * 320 + x] = color;
                if (writes) {
                    ++*writes;
                }
            }
        }
        return 1;
    }
    a.shade = b.shade = c.shade = 0;
    return ki_projected_shaded_triangle(pixels, &color, 1, a, b, c, writes);
}

static inline uint16_t ki_projected_bgr_to_rgba(unsigned word) {
    return ((word & 31) << 11) | ((word & 992) << 1) | ((word >> 9) & 62) | 1;
}

static inline int32_t ki_projected_edge_color(uint16_t word, int rgba) {
    if (!rgba) {
        return (int16_t)word;
    }
    return ((word >> 11) & 31) | ((word >> 1) & 992) | ((word & 62) << 9);
}

/* Each weighted sum fits its own five-bit channel. The masks remove the
 * bits that would spill across channels when shifted. */
static inline unsigned ki_projected_edge_rgba_mix(unsigned base, unsigned other, unsigned part) {
    base &= 0xfffeu;
    other &= 0xfffeu;
    if (part == 2) {
        return (((base & 0xf7bcu) >> 1) + ((other & 0xf7bcu) >> 1)) | 1u;
    }
    return (base - ((base & 0xe738u) >> 2) + ((other & 0xe738u) >> 2)) | 1u;
}

/* 1cd40: directional edge smoothing, applying the arcade's packed BGR
 * weights in the chosen framebuffer format. */
static inline __attribute__((always_inline)) int ki_projected_edge_draw(uint16_t pixels[76800],
                                                                        int x0, int y0, int x1,
                                                                        int y1, unsigned *writes,
                                                                        int rgba, int native_rgba) {
    unsigned a = (x0 <= 0 ? 8u : x0 >= 319 ? 4u : 0u) | (y0 <= 0 ? 2u : y0 >= 239 ? 1u : 0u);
    unsigned b = (x1 <= 0 ? 8u : x1 >= 319 ? 4u : 0u) | (y1 <= 0 ? 2u : y1 >= 239 ? 1u : 0u);
    if ((a & b) || y0 == y1) {
        return 1;
    }
    int forward = y0 < y1;
    if (!forward) {
        int t = x0;
        x0 = x1;
        x1 = t;
        t = y0;
        y0 = y1;
        y1 = t;
    }
    int32_t dx = ki_raster_div(ki_raster_shift(ki_raster_sub(x1, x0), 16), y1 - y0);
    int end = y1 < 239 ? y1 : 238;
    int32_t x = ki_raster_add(ki_raster_shift(x0, 16), 32768);
    if (dx <= -131072 || dx >= 131072) {
        /* The opposite-slope entry calculates without storing its FIRST
         * row, then joins the same horizontal loop on subsequent rows.
         * Its destination is the previous row, not the next row. */
        int opposite = (forward && dx > 0) || (!forward && dx < 0);
        int neighbor_row = opposite ? -1 : 1;
        if (opposite) {
            ++y0;
            x = ki_raster_add(x, dx);
            ++end;
        }
        int width = (int)((dx < 0 ? 0u - (uint32_t)dx : (uint32_t)dx) >> 16),
            direction = forward ? -1 : 1;
        int32_t step = 65535 / width;
        for (int y = y0; y < end; ++y, x = ki_raster_add(x, dx)) {
            int original = x >> 16, last = original + direction * width, first = original;
            if (y <= 0 || first > 318 || last < 1) {
                continue;
            }
            if (first < 1) {
                first = 1;
            }
            if (last > 318) {
                last = 318;
            }
            int32_t fraction = 0;
            for (int col = first, j = 0; direction > 0 ? col <= last : col >= last;
                 col += direction, ++j) {
                unsigned part = ((uint32_t)fraction >> 14) & 3u;
                /* 1d18c/1d510 skip both loads and stores for part 0. Its
                 * unclipped destination can fall before the canvas here. */
                if (!part) {
                    fraction = ki_raster_add(fraction, step);
                    continue;
                }
                int src = y * 320 + col, dst = (y + neighbor_row) * 320 + original + direction * j;
                if (src < 0 || src >= 76800) {
                    return 0;
                }
                /* Source wide edges can write into the framebuffer guard.
                 * Keep advancing the DDA, retaining every visible store. */
                if (dst < 0 || dst >= 76800) {
                    fraction = ki_raster_add(fraction, step);
                    continue;
                }
                if (ki_feedback_region_edge_dependency((unsigned)src, (unsigned)dst)) {
                    fraction = ki_raster_add(fraction, step);
                    continue;
                }
                if (native_rgba) {
                    unsigned value = pixels[dst], other = pixels[src];
                    pixels[dst] = part == 3 ? ki_projected_edge_rgba_mix(other, value, part)
                                            : ki_projected_edge_rgba_mix(value, other, part);
                } else {
                    int32_t value = ki_projected_edge_color(pixels[dst], rgba);
                    int32_t other = ki_projected_edge_color(pixels[src], rgba);
                    if (part == 1) {
                        value = value - ((value >> 2) & 0x1ce7) + ((other >> 2) & 0x1ce7);
                    } else if (part == 2) {
                        value = ((value >> 1) & 0x3def) + ((other >> 1) & 0x3def);
                    } else if (part == 3) {
                        value = other - ((other >> 2) & 0x1ce7) + ((value >> 2) & 0x1ce7);
                    }
                    pixels[dst] = rgba ? ki_projected_bgr_to_rgba(value) : (uint16_t)value;
                }
                if (writes) {
                    ++*writes;
                }
                fraction = ki_raster_add(fraction, step);
            }
        }
        return 1;
    }
    for (int y = y0; y <= end; ++y, x = ki_raster_add(x, dx)) {
        int col = x >> 16;
        if (y <= 0 || col < 1 || col > 318 || !ki_feedback_region_row(y)) {
            continue;
        }
        unsigned frac = ((uint32_t)x >> 14) & 3u;
        int offset = y * 320 + col;
        if (native_rgba) {
            if (frac == 0 && !forward) {
                continue;
            }
            unsigned value = pixels[offset], neighbor = pixels[offset + (forward ? 1 : -1)];
            bool weight_neighbor = forward ? frac == 1 : frac == 3;
            pixels[offset] = frac == 0         ? neighbor | 1u
                             : weight_neighbor ? ki_projected_edge_rgba_mix(neighbor, value, frac)
                                               : ki_projected_edge_rgba_mix(value, neighbor, frac);
            if (writes) {
                ++*writes;
            }
            continue;
        }
        int32_t value = ki_projected_edge_color(pixels[offset], rgba);
        int32_t neighbor = ki_projected_edge_color(pixels[offset + (forward ? 1 : -1)], rgba);
        if (frac == 0) {
            if (!forward) {
                continue;
            }
            value = neighbor;
        } else if (frac == 1) {
            int32_t base = forward ? neighbor : value, other = forward ? value : neighbor;
            value = base - ((base >> 2) & 0x1ce7) + ((other >> 2) & 0x1ce7);
        } else if (frac == 2) {
            value = ((value >> 1) & 0x3def) + ((neighbor >> 1) & 0x3def);
        } else {
            int32_t base = forward ? value : neighbor, other = forward ? neighbor : value;
            value = base - ((base >> 2) & 0x1ce7) + ((other >> 2) & 0x1ce7);
        }
        pixels[offset] = rgba ? ki_projected_bgr_to_rgba(value) : (uint16_t)value;
        if (writes) {
            ++*writes;
        }
    }
    return 1;
}

static inline int ki_projected_edge_format(uint16_t pixels[76800], int x0, int y0, int x1, int y1,
                                           unsigned *writes, int rgba) {
    return ki_projected_edge_draw(pixels, x0, y0, x1, y1, writes, rgba, 0);
}

static inline int ki_projected_edge_native_rgba(uint16_t pixels[76800], int x0, int y0, int x1,
                                                int y1, unsigned *writes) {
    return ki_projected_edge_draw(pixels, x0, y0, x1, y1, writes, 1, 1);
}

static inline int ki_projected_edge(uint16_t pixels[76800], int x0, int y0, int x1, int y1,
                                    unsigned *writes) {
    return ki_projected_edge_format(pixels, x0, y0, x1, y1, writes, 0);
}
#endif
