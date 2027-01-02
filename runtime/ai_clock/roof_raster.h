#pragma once
#include "core/render/projected_raster.h"

/* Foreground work for projected READY polygons. Input is integer screen
 * geometry in submission order, before the rasterizer sorts equal heights.
 * Material numbers follow KiProjectedDrawPrimitive. Only opaque fills. */
enum { ROOF_SOLID, ROOF_TEXTURE, ROOF_SHADE };

static inline int roof_clip_cost(int x, int y, int border) {
    return (x >= 320 - border) + (y >= 240 - border) - (x < border) - (y < border);
}

static inline int32_t roof_x(int x) {
    return ki_raster_add(ki_raster_shift(x, 16), 32768);
}

static inline int32_t roof_slope(KiShadedVertex a, KiShadedVertex b) {
    return ki_raster_div(ki_raster_shift(ki_raster_sub(b.x, a.x), 16), b.y - a.y);
}

/* Optional Compare deadline relative to polygon entry. Unsupported
 * instruction groups leave end at zero. */
typedef struct {
    unsigned due, end;
} KiRoofDeadline;

/* 1AA00, 1B9AC and 1C740 and their reverse walks. Both the middle
 * scanline and the bottom one are inclusive. The long edge continues
 * at the next row. No texture or palette fetch affects branch timing. */
static inline unsigned roof_rows(unsigned kind, int y, int end, int32_t x, int32_t z, int32_t dx,
                                 int32_t dz, bool reverse, unsigned origin, KiRoofDeadline *clock) {
    unsigned cost = end >= 240;
    if (end >= 240) {
        end = 239;
    }
    for (; y <= end; y++, x = ki_raster_add(x, dx), z = ki_raster_add(z, dz)) {
        if (y < 0) {
            cost += kind == ROOF_TEXTURE ? 9 : kind == ROOF_SHADE ? 8 : 7;
            continue;
        }
        int l = (reverse ? z : x) >> 16, r = (reverse ? x : z) >> 16;
        if (l >= 320 || r < 0) {
            cost += (kind == ROOF_TEXTURE ? 17 : kind == ROOF_SHADE ? 15 : 13) + 2 * (l < 320);
            continue;
        }
        /* BC4C/BD8C reach the horizontal clipping target after the
         * row test, eight setup instructions and two branches. */
        if (kind == ROOF_TEXTURE && clock && l >= 0 && clock->due >= origin + cost &&
            clock->due < origin + cost + 14) {
            clock->end = origin + cost + 14;
        }
        if (l < 0) {
            cost += reverse || kind == ROOF_SOLID ? 1 : kind == ROOF_TEXTURE ? 16 : 9;
            l = 0;
        }
        if (r >= 320) {
            cost += !reverse || kind == ROOF_SOLID ? 1 : kind == ROOF_TEXTURE ? 15 : 8;
            r = 319;
        }
        unsigned pixels = l <= r ? (unsigned)(r - l + 1) : 0;
        if (kind == ROOF_TEXTURE) {
            /* BD04/BE40. A texture load splits each pixel into
             * eight cycles followed by six through the store. */
            unsigned first = origin + cost + 45;
            /* BCC4/BE00 through entry to the first pixel. */
            if (clock && pixels && clock->due >= first - 28 && clock->due < first) {
                clock->end = first;
            }
            if (clock && clock->due >= first && clock->due < first + 14 * pixels) {
                unsigned offset = (clock->due - first) % 14;
                clock->end = clock->due + (offset < 8 ? 8 : 14) - offset;
            }
            cost += 51 + (pixels != 0) + 14 * pixels;
        } else if (kind == ROOF_SHADE) {
            cost += 27 + reverse + 8 * pixels;
        } else {
            /* AA74 tests aligned doublewords in address order. AB64
             * swaps the endpoints, so reverse spans use halfwords. */
            unsigned blocks = !reverse && l / 4 < r / 4 ? (unsigned)(r / 4 - l / 4) : pixels;
            cost += 31 + (pixels != 0) + 3 * blocks;
        }
    }
    return cost;
}

static inline void roof_swap(KiShadedVertex *a, KiShadedVertex *b) {
    KiShadedVertex t = *a;
    *a = *b;
    *b = t;
}

static inline unsigned roof_triangle_work(unsigned kind, KiShadedVertex a, KiShadedVertex b,
                                          KiShadedVertex c, KiRoofDeadline *clock) {
    unsigned cost = 108 + roof_clip_cost(a.x, a.y, 0) + roof_clip_cost(b.x, b.y, 0) +
                    roof_clip_cost(c.x, c.y, 0);
    if (ki_raster_clip(a) & ki_raster_clip(b) & ki_raster_clip(c)) {
        return cost;
    }
    unsigned swap = kind == ROOF_TEXTURE ? 12 : kind == ROOF_SHADE ? 9 : 7;
    if (a.y >= b.y) {
        roof_swap(&a, &b);
        cost += swap;
    }
    if (b.y >= c.y) {
        roof_swap(&b, &c);
        cost += swap;
    }
    if (a.y >= b.y) {
        roof_swap(&a, &b);
        cost += swap;
    }
    if (a.y == b.y || b.y == c.y) {
        bool top = a.y == b.y;
        if (top ? b.x < a.x : b.x < c.x) {
            roof_swap(&b, top ? &a : &c);
            cost += swap - (kind == ROOF_SOLID);
        }
        if (a.y == c.y) {
            /* Even 1B998's no-store loop visits every pixel. */
            int l = a.x < c.x ? a.x : c.x, r = b.x > c.x ? b.x : c.x;
            cost +=
                (kind == ROOF_SOLID ? 50 : 42) + (a.x >= c.x) + (b.x <= c.x) + (l < 0) + (r >= 320);
            return cost + 3 * ((r >= 320 ? 319 : r) - (l < 0 ? 0 : l) + 1);
        }
        bool zero = b.x == (top ? a.x : c.x);
        cost += kind == ROOF_TEXTURE ? 293 - 80 * zero : kind == ROOF_SHADE ? 211 - 40 * zero : 136;
        /* Flat-top textures enter BC28 via B684, two cycles later
         * relative to the full draw than the B594 flat-bottom walk. */
        unsigned origin = cost - 43 + 2 * (kind == ROOF_TEXTURE && top);
        /* The second UV divide in a flat-top texture holds MFLO
         * through the load at 1B654. Resume at 1B658. */
        if (clock && kind == ROOF_TEXTURE && top && !zero &&
            clock->due >= origin - 97 && clock->due < origin - 55) {
            clock->end = origin - 55;
        }
        return cost + roof_rows(kind, a.y, c.y, roof_x(a.x), roof_x(top ? b.x : a.x),
                                roof_slope(a, c), top ? roof_slope(b, c) : roof_slope(a, b), false,
                                origin, clock);
    }
    int32_t dx = roof_slope(a, c), dz = roof_slope(a, b);
    int upper = b.y - a.y;
    int span = (ki_raster_mul(dz, upper) >> 16) - (ki_raster_mul(dx, upper) >> 16);
    bool reverse = dx >= dz;
    /* B760 and C51C subtract in opposite order. A zero span skips
     * both UV divides or the single shade divide. */
    if (kind == ROOF_TEXTURE) {
        cost += 401 + (span <= 0) - 78 * (span == 0);
    } else if (kind == ROOF_SHADE) {
        cost += 313 + (span >= 0) - 40 * (span == 0);
    } else {
        cost += 215;
    }
    cost -= 2 * reverse;
    int32_t x = roof_x(a.x);
    /* Texture cost includes eight return and 35 restore cycles. Upper rows also
     * precede a four-cycle return, 25 instructions including a
     * division (+34) and eight cycles entering the lower walk. */
    cost += roof_rows(kind, a.y, b.y, x, x, dx, dz, reverse, cost - 114, clock);
    dz = roof_slope(b, c);
    x = ki_raster_add(x, ki_raster_mul(dx, upper + 1));
    return cost + roof_rows(kind, b.y + 1, c.y, x, ki_raster_add(roof_x(b.x), dz), dx, dz, reverse,
                            cost - 43, clock);
}

static inline unsigned roof_triangle_cycles(unsigned kind, KiShadedVertex a, KiShadedVertex b,
                                            KiShadedVertex c) {
    return roof_triangle_work(kind, a, b, c, NULL);
}

/* 1CD40 smooths only the interior. The two directions have different
 * zero-fraction branches and different first/last row handling. */
static inline unsigned roof_edge_cycles(int x0, int y0, int x1, int y1) {
    unsigned cost = 88 + roof_clip_cost(x0, y0, 1) + roof_clip_cost(x1, y1, 1);
    if ((x0 <= 0 && x1 <= 0) || (x0 >= 319 && x1 >= 319) || (y0 <= 0 && y1 <= 0) ||
        (y0 >= 239 && y1 >= 239)) {
        return cost;
    }
    cost += 2;
    if (y0 == y1) {
        return cost;
    }
    bool forward = y0 < y1;
    KiShadedVertex a = {x0, y0, 0}, b = {x1, y1, 0};
    if (!forward) {
        roof_swap(&a, &b);
        cost += 7;
    }
    int32_t x = roof_x(a.x), dx = roof_slope(a, b);
    int y = a.y, end = b.y >= 239 ? 238 : b.y;
    cost += 70 + 2 * (dx <= 0) + (b.y >= 239);
    if (dx > -131072 && dx < 131072) {
        for (; y <= end; y++, x = ki_raster_add(x, dx)) {
            int col = x >> 16;
            unsigned part = ((uint32_t)x >> 14) & 3;
            cost += y <= 0      ? 6
                    : col > 318 ? 11
                    : col < 1   ? 13
                    : !part     ? 21 + forward
                                : 28 + (part == 1);
        }
        return cost;
    }
    cost += 51;
    bool first = forward == (dx > 0);
    int width = (dx < 0 ? 0u - (uint32_t)dx : (uint32_t)dx) >> 16;
    unsigned step = 65535u / width;
    /* One endpoint computes the blend without a store. */
    int col = ki_raster_add(x, ki_raster_mul(dx, first ? 0 : end - y)) >> 16;
    cost += (first ? y : end) <= 0 ? 0 : col > 318 ? 4 : col < 1 ? 6 : 15 + first;
    if (first) {
        y++;
        end++;
        x = ki_raster_add(x, dx);
    }
    for (; y < end; y++, x = ki_raster_add(x, dx)) {
        int start = x >> 16, last = start + (forward ? -width : width);
        if (y <= 0 || start > 318 || last < 1) {
            cost += y <= 0 ? 6 : start > 318 ? 12 : 15;
            continue;
        }
        cost += 26 + (start < 1) + (last > 318);
        if (start < 1) {
            start = 1;
        }
        if (last > 318) {
            last = 318;
        }
        int count = 1 + (forward ? start - last : last - start);
        for (int i = 0; i < count; i++) {
            unsigned part = (i * step >> 14) & 3;
            cost += !part ? 11 : 18 + (part == 1);
        }
    }
    return cost;
}
