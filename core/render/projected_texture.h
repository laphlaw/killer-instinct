/* Textured triangle rasterizers for the projected stages, with the arcade's
 * fixed-point sampling and the texture filter used for each level of
 * detail. */

#ifndef KI_PROJECTED_TEXTURE_H
#define KI_PROJECTED_TEXTURE_H
#include "projected_raster.h"

/* 1b0c0/1b4c4..1bc18: opaque 64x64 sampling (fp=7). UV has 20 fractional
 * bits, signed 32-bit slopes that wrap, and the arcade's subpixel
 * correction. Coordinates wrap at 63; texture words stay in arcade
 * encoding. 1b164 shares the edge setup with a separate 512x256 sampler. */
typedef struct {
    int32_t x, y, u, v;
} KiTexturedVertex;

/* 151e0..15224: the sum wraps at 32 bits before the signed >>17. */
static inline unsigned ki_projected_texture_lod(const int32_t scale[4]) {
    int32_t sum = 0;
    for (unsigned i = 0; i < 4; ++i) {
        sum = ki_raster_add(sum, scale[i]);
    }
    int q = sum >> 17;
    return q >= 18 ? 0u : q >= 12 ? 32u : q >= 6 ? 64u : 96u;
}

/* 15ee8..160c8 uses the same 3x3 kernel for all three LOD banks in v1.5d:
 * corner 1, axial 2, center 4. Trim at the image edges, normalize each 5-bit
 * channel with integer division, and drop the high bit. */
/* Three independent 10-bit lanes; the complete weighted sum in each is
 * at most31*16=496. No lane carry or unsigned32 overflow is possible. */
static inline uint32_t ki_projected_texture_filter_lanes(uint16_t value) {
    return (value & 31u) | ((value & 0x03e0u) << 5) | ((value & 0x7c00u) << 10);
}

static inline int ki_projected_texture_filter64_scalar(uint16_t *out, const uint16_t *source,
                                                       size_t colors) {
    if (!out || !source || out == source || colors != 4096) {
        return 0;
    }
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            if (x > 0 && x < 63 && y > 0 && y < 63) {
                const uint16_t *p = source + y * 64 + x;
                uint32_t top = ki_projected_texture_filter_lanes(p[-65]) +
                               2u * ki_projected_texture_filter_lanes(p[-64]) +
                               ki_projected_texture_filter_lanes(p[-63]);
                uint32_t middle = ki_projected_texture_filter_lanes(p[-1]) +
                                  2u * ki_projected_texture_filter_lanes(p[0]) +
                                  ki_projected_texture_filter_lanes(p[1]);
                uint32_t bottom = ki_projected_texture_filter_lanes(p[63]) +
                                  2u * ki_projected_texture_filter_lanes(p[64]) +
                                  ki_projected_texture_filter_lanes(p[65]);
                uint32_t sum = top + 2u * middle + bottom;
                out[y * 64 + x] = (uint16_t)(((sum >> 4) & 31u) | (((sum >> 14) & 31u) << 5) |
                                             (((sum >> 24) & 31u) << 10));
                continue;
            }
            unsigned total = 0, channel[3] = {0, 0, 0};
            for (int row = -1; row <= 1; ++row) {
                for (int col = -1; col <= 1; ++col) {
                    int sx = x + col, sy = y + row;
                    if (sx < 0 || sx >= 64 || sy < 0 || sy >= 64) {
                        continue;
                    }
                    unsigned weight = (row == 0 ? 2u : 1u) * (col == 0 ? 2u : 1u),
                             value = source[sy * 64 + sx];
                    total += weight;
                    for (unsigned k = 0; k < 3; ++k) {
                        channel[k] += ((value >> (k * 5)) & 31u) * weight;
                    }
                }
            }
            out[y * 64 + x] = (uint16_t)((channel[0] / total) | ((channel[1] / total) << 5) |
                                         ((channel[2] / total) << 10));
        }
    }
    return 1;
}

/* Cache horizontal sums only for independent storage. Conservatively retain
 * scalar read/write order across virtual segments (including N64 KSEG aliases). */
static inline int ki_projected_texture_filter_disjoint(const uint16_t *out,
                                                       const uint16_t *source) {
    uintptr_t a = (uintptr_t)out, b = (uintptr_t)source;
    return (a >> 29) == (b >> 29) && (a <= b ? b - a : a - b) >= 8192;
}

static inline int ki_projected_texture_filter64(uint16_t *out, const uint16_t *source,
                                                size_t colors) {
    if (!out || !source || out == source || colors != 4096) {
        return 0;
    }
    if (!ki_projected_texture_filter_disjoint(out, source)) {
        return ki_projected_texture_filter64_scalar(out, source, colors);
    }
    uint32_t horizontal[3][64];
    for (unsigned y = 0; y < 64; ++y) {
        uint32_t *h = horizontal[y % 3];
        const uint16_t *row = source + y * 64;
        uint32_t left = ki_projected_texture_filter_lanes(row[0]);
        uint32_t center = ki_projected_texture_filter_lanes(row[1]);
        for (unsigned x = 1; x < 63; ++x) {
            uint32_t right = ki_projected_texture_filter_lanes(row[x + 1]);
            h[x] = left + 2u * center + right;
            left = center;
            center = right;
        }
        if (y < 2) {
            continue;
        }
        const uint32_t *above = horizontal[(y + 1) % 3], *middle = horizontal[(y + 2) % 3];
        for (unsigned x = 1; x < 63; ++x) {
            uint32_t sum = above[x] + 2u * middle[x] + h[x];
            out[(y - 1) * 64 + x] = (uint16_t)(((sum >> 4) & 31u) | (((sum >> 14) & 31u) << 5) |
                                               (((sum >> 24) & 31u) << 10));
        }
    }
    /* Original boundary normalization and source-high-bit behavior. */
    for (int y = 0; y < 64; ++y) {
        for (int x = 0; x < 64; ++x) {
            if (x > 0 && x < 63 && y > 0 && y < 63) {
                continue;
            }
            unsigned total = 0, channel[3] = {0, 0, 0};
            for (int row = -1; row <= 1; ++row) {
                for (int col = -1; col <= 1; ++col) {
                    int sx = x + col, sy = y + row;
                    if (sx < 0 || sx >= 64 || sy < 0 || sy >= 64) {
                        continue;
                    }
                    unsigned weight = (row == 0 ? 2u : 1u) * (col == 0 ? 2u : 1u),
                             value = source[sy * 64 + sx];
                    total += weight;
                    for (unsigned k = 0; k < 3; ++k) {
                        channel[k] += ((value >> (k * 5)) & 31u) * weight;
                    }
                }
            }
            out[y * 64 + x] = (uint16_t)((channel[0] / total) | ((channel[1] / total) << 5) |
                                         ((channel[2] / total) << 10));
        }
    }
    return 1;
}

static inline uint64_t ki_texture64_pack_uv(uint32_t u, uint32_t v) {
    /* The address needs bits 20–25. A span visits at most 320 pixels,
     * so the nine intervening bits absorb every U carry into bit 26. */
    return ((uint64_t)(v & 0x03ffffffu) << 35) | (u & 0x03ffffffu);
}

static inline void ki_texture64_draw_span(uint16_t *target, const uint16_t *texture, unsigned count,
                                          int step, uint64_t uv, uint64_t delta) {
    for (unsigned i = 0; i < count; ++i) {
        const unsigned index = ((uv >> 20) & 63u) | ((uv >> 49) & 0xfc0u);
        target[step * (int)i] = texture[index];
        uv += delta;
    }
}

static inline int ki_raster_texture_rows(uint16_t *pixels, const uint16_t *texture, int32_t *long_x,
                                         int32_t *short_x, int32_t uv[2], int32_t long_dx,
                                         int32_t short_dx, const int32_t dy[2], const int32_t dx[2],
                                         int y, int end, int reverse, bool full_frame,
                                         unsigned *writes) {
    if (end > 239) {
        end = 239;
    }
    if (ki_feedback_region_mode == 1) {
        if (y <= end) {
            uint32_t count = (uint32_t)end - (uint32_t)y + 1;
            *long_x = (int32_t)((uint32_t)*long_x + count * (uint32_t)long_dx);
            *short_x = (int32_t)((uint32_t)*short_x + count * (uint32_t)short_dx);
            for (unsigned k = 0; k < 2; ++k) {
                uv[k] = (int32_t)((uint32_t)uv[k] + count * (uint32_t)dy[k]);
            }
        }
        return 1;
    }
    for (; y <= end; ++y) {
        int left = (reverse ? *short_x : *long_x) >> 16,
            right = (reverse ? *long_x : *short_x) >> 16;
        if (y >= 0 && left <= 319 && right >= 0 && ki_feedback_region_row(y)) {
            int32_t value[2] = {uv[0], uv[1]};
            if (reverse) {
                if (right > 319) {
                    for (unsigned k = 0; k < 2; ++k) {
                        value[k] = ki_raster_add(value[k], ki_raster_mul(right - 319, dx[k]));
                    }
                    right = 319;
                }
                if (left < 0) {
                    left = 0;
                }
            } else {
                if (left < 0) {
                    for (unsigned k = 0; k < 2; ++k) {
                        value[k] = ki_raster_add(value[k], ki_raster_mul(-left, dx[k]));
                    }
                    left = 0;
                }
                if (right > 319) {
                    right = 319;
                }
            }
            /* Source dmult/dsra keeps the signed64 product until after >>20. */
            int32_t fraction = (int32_t)(((uint32_t)*long_x & 65535u) << 4);
            for (unsigned k = 0; k < 2; ++k) {
                int32_t correction = (int32_t)(((int64_t)fraction * dx[k]) >> 20);
                value[k] = reverse ? ki_raster_add(value[k], correction)
                                   : ki_raster_sub(value[k], correction);
            }
            if (KI_FAST_TEXTURE_SPANS && !full_frame && left <= right) {
                const unsigned count = right - left + 1;
                ki_texture64_draw_span(pixels + y * 320 + (reverse ? right : left), texture, count,
                                       reverse ? -1 : 1, ki_texture64_pack_uv(value[0], value[1]),
                                       ki_texture64_pack_uv(dx[0], dx[1]));
                if (writes) {
                    *writes += count;
                }
            } else {
                for (int x = reverse ? right : left; reverse ? x >= left : x <= right;
                     x += reverse ? -1 : 1) {
                    unsigned u = (unsigned)(value[0] >> 20) & (full_frame ? 511u : 63u);
                    unsigned v = (unsigned)(value[1] >> 20) & (full_frame ? 255u : 63u);
                    pixels[y * 320 + x] = texture[v * (full_frame ? 512 : 64) + u];
                    if (writes) {
                        ++*writes;
                    }
                    for (unsigned k = 0; k < 2; ++k) {
                        value[k] = ki_raster_add(value[k], dx[k]);
                    }
                }
            }
        }
        *long_x = ki_raster_add(*long_x, long_dx);
        *short_x = ki_raster_add(*short_x, short_dx);
        for (unsigned k = 0; k < 2; ++k) {
            uv[k] = ki_raster_add(uv[k], dy[k]);
        }
    }
    return 1;
}

static inline int ki_projected_texture_triangle(uint16_t pixels[76800], const uint16_t *texture,
                                                KiTexturedVertex a, KiTexturedVertex b,
                                                KiTexturedVertex c, bool full_frame,
                                                unsigned *writes) {
    if (!pixels || !texture) {
        return 0;
    }
    /* PLAN has no fill outputs or scanline state escaping this API. */
    if (ki_feedback_region_mode == 1) {
        return 1;
    }
    if (ki_raster_clip((KiShadedVertex){a.x, a.y, 0}) &
        ki_raster_clip((KiShadedVertex){b.x, b.y, 0}) &
        ki_raster_clip((KiShadedVertex){c.x, c.y, 0})) {
        return 1;
    }
    KiTexturedVertex temp;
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
        return 1; /* 1b924 loops without storing. */
    }
    int32_t long_dx, short_dx, dy[2], dx[2] = {0, 0};
    int32_t long_x = ki_raster_add(ki_raster_shift(a.x, 16), 32768), short_x = long_x;
    int32_t uv[2] = {ki_raster_shift(a.u, 20), ki_raster_shift(a.v, 20)};
    if (b.y == c.y) {
        if (b.x < c.x) {
            temp = b;
            b = c;
            c = temp;
        }
        int height = b.y - a.y, span = b.x - c.x;
        long_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, a.x), 16), height);
        short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(b.x, a.x), 16), height);
        int32_t av[2] = {a.u, a.v}, bv[2] = {b.u, b.v}, cv[2] = {c.u, c.v};
        for (unsigned k = 0; k < 2; ++k) {
            if (span) {
                dx[k] = ki_raster_div(ki_raster_shift(ki_raster_sub(bv[k], cv[k]), 20), span);
            }
            dy[k] = ki_raster_div(ki_raster_shift(ki_raster_sub(cv[k], av[k]), 20), height);
        }
        return ki_raster_texture_rows(pixels, texture, &long_x, &short_x, uv, long_dx, short_dx, dy,
                                      dx, a.y, b.y, 0, full_frame, writes);
    }
    if (a.y == b.y) {
        if (b.x < a.x) {
            temp = a;
            a = b;
            b = temp;
        }
        int height = c.y - a.y, span = b.x - a.x;
        long_x = ki_raster_add(ki_raster_shift(a.x, 16), 32768);
        short_x = ki_raster_add(ki_raster_shift(b.x, 16), 32768);
        uv[0] = ki_raster_shift(a.u, 20);
        uv[1] = ki_raster_shift(a.v, 20);
        long_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, a.x), 16), height);
        short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, b.x), 16), height);
        int32_t av[2] = {a.u, a.v}, bv[2] = {b.u, b.v}, cv[2] = {c.u, c.v};
        for (unsigned k = 0; k < 2; ++k) {
            if (span) {
                dx[k] = ki_raster_div(ki_raster_shift(ki_raster_sub(bv[k], av[k]), 20), span);
            }
            dy[k] = ki_raster_div(ki_raster_shift(ki_raster_sub(cv[k], av[k]), 20), height);
        }
        return ki_raster_texture_rows(pixels, texture, &long_x, &short_x, uv, long_dx, short_dx, dy,
                                      dx, a.y, c.y, 0, full_frame, writes);
    }
    int height = c.y - a.y, upper = b.y - a.y;
    long_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, a.x), 16), height);
    short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(b.x, a.x), 16), upper);
    int span = (ki_raster_mul(short_dx, upper) >> 16) - (ki_raster_mul(long_dx, upper) >> 16);
    if (span < 0) {
        span = -span;
    }
    int32_t av[2] = {a.u, a.v}, bv[2] = {b.u, b.v}, cv[2] = {c.u, c.v};
    for (unsigned k = 0; k < 2; ++k) {
        dy[k] = ki_raster_div(ki_raster_shift(ki_raster_sub(cv[k], av[k]), 20), height);
        int32_t middle = ki_raster_add(uv[k], ki_raster_mul(dy[k], upper));
        if (span) {
            dx[k] = ki_raster_div(ki_raster_sub(ki_raster_shift(bv[k], 20), middle), span);
        }
    }
    int reverse = long_dx >= short_dx;
    if (!ki_raster_texture_rows(pixels, texture, &long_x, &short_x, uv, long_dx, short_dx, dy, dx,
                                a.y, b.y, reverse, full_frame, writes)) {
        return 0;
    }
    if (b.y >= 239) {
        return 1;
    }
    short_dx = ki_raster_div(ki_raster_shift(ki_raster_sub(c.x, b.x), 16), c.y - b.y);
    short_x = ki_raster_add(ki_raster_add(ki_raster_shift(b.x, 16), 32768), short_dx);
    return ki_raster_texture_rows(pixels, texture, &long_x, &short_x, uv, long_dx, short_dx, dy, dx,
                                  b.y + 1, c.y, reverse, full_frame, writes);
}

static inline int ki_projected_texture64_triangle(uint16_t pixels[76800], const uint16_t *texture,
                                                  size_t colors, KiTexturedVertex a,
                                                  KiTexturedVertex b, KiTexturedVertex c,
                                                  unsigned *writes) {
    if (colors != 4096) {
        return 0;
    }
    return ki_projected_texture_triangle(pixels, texture, a, b, c, false, writes);
}
#endif
