#pragma once

#include <stdbool.h>
#include <string.h>
#include "scaled_additive_rgba.h"

/* Decoded palette byte offsets for the original type-1 group 6 frame. */
enum { GROUP6_WIDTH = 40, GROUP6_HEIGHT = 39 };

typedef struct {
    uint8_t index[GROUP6_HEIGHT][GROUP6_WIDTH];
    uint8_t first[GROUP6_HEIGHT], last[GROUP6_HEIGHT];
    bool solid[GROUP6_HEIGHT];
    int origin_x, origin_y;
    bool loaded;
} KiGroup6Frame;

/* The fighter painter includes this header for the kernels below, without
 * drawing the impact itself; hence unused on the three drawing functions. */
static __attribute__((unused)) void ki_group6_load(KiGroup6Frame *frame, const uint8_t *raw) {
    *frame = (KiGroup6Frame){0};
    memset(frame->index, UINT8_MAX, sizeof frame->index);
    if (ki_fx_le16(raw + 4) != GROUP6_WIDTH || ki_fx_le16(raw + 6) != GROUP6_HEIGHT) {
        return;
    }
    frame->origin_x = (int16_t)ki_fx_le16(raw);
    frame->origin_y = (int16_t)ki_fx_le16(raw + 2);
    const uint8_t *next = raw + 8;
    for (unsigned y = 0; y < GROUP6_HEIGHT; ++y) {
        const uint8_t *p = next + 1;
        next += *next;
        unsigned x = 0;
        frame->first[y] = GROUP6_WIDTH;
        frame->solid[y] = true;
        while (p < next) {
            x += *p++;
            if (frame->last[y] && x != frame->last[y]) {
                frame->solid[y] = false;
            }
            while (p < next) {
                unsigned code = *p++;
                if (!code) {
                    break;
                }
                unsigned count = (code & 7) + 1;
                if (x + count > GROUP6_WIDTH) {
                    return;
                }
                if (x < frame->first[y]) {
                    frame->first[y] = x;
                }
                while (count--) {
                    frame->index[y][x++] = (code >> 3) * 2;
                }
                frame->last[y] = x;
            }
        }
    }
    frame->loaded = true;
}

typedef uint64_t KiGroup6Quad __attribute__((may_alias));

/* The four source lanes each have their high bit clear. The framebuffer
 * word is already ordered in native-endian 16-bit lanes. */
static inline uint64_t ki_group6_add_quad(uint64_t s, uint64_t rgba) {
    uint64_t d = ((rgba >> 11) & UINT64_C(0x001f001f001f001f)) |
                 ((rgba >> 1) & UINT64_C(0x03e003e003e003e0)) |
                 ((rgba & UINT64_C(0x003e003e003e003e)) << 9);
    uint64_t sum = s + d;
    uint64_t carry = (s ^ d ^ sum) & UINT64_C(0x8420842084208420);
    uint64_t out = sum | (carry - (carry >> 5));
    return ((out & UINT64_C(0x001f001f001f001f)) << 11) |
           ((out & UINT64_C(0x03e003e003e003e0)) << 1) |
           ((out >> 9) & UINT64_C(0x003e003e003e003e)) | UINT64_C(0x0001000100010001);
}

/* Validated solid rows use byte offsets from the current 16-bit palette;
 * holes are the only entries whose byte offset is UINT8_MAX. */
static inline unsigned ki_group6_palette_byte(const uint16_t *palette, unsigned offset) {
    return *(const uint16_t *)((const uint8_t *)palette + offset);
}

static inline __attribute__((always_inline)) uint64_t ki_group6_gather4(const uint8_t *source,
                                                                        const uint8_t *columns,
                                                                        const uint16_t *palette) {
#if defined(__mips__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    /* Schedule independent byte fetches before the next dependency level.
     * All addresses are within the validated solid row and palette. */
    uintptr_t a, b, c, d;
    uint64_t result;
    __asm__(".set push\n\t"
            ".set noreorder\n\t"
            "lbu %[a],0(%[cols])\n\t"
            "lbu %[b],1(%[cols])\n\t"
            "lbu %[c],2(%[cols])\n\t"
            "lbu %[d],3(%[cols])\n\t"
            "addu %[a],%[a],%[src]\n\t"
            "addu %[b],%[b],%[src]\n\t"
            "addu %[c],%[c],%[src]\n\t"
            "addu %[d],%[d],%[src]\n\t"
            "lbu %[a],0(%[a])\n\t"
            "lbu %[b],0(%[b])\n\t"
            "lbu %[c],0(%[c])\n\t"
            "lbu %[d],0(%[d])\n\t"
            "addu %[a],%[a],%[pal]\n\t"
            "addu %[b],%[b],%[pal]\n\t"
            "addu %[c],%[c],%[pal]\n\t"
            "addu %[d],%[d],%[pal]\n\t"
            "lhu %[a],0(%[a])\n\t"
            "lhu %[b],0(%[b])\n\t"
            "lhu %[c],0(%[c])\n\t"
            "lhu %[d],0(%[d])\n\t"
            "dsll32 %[a],%[a],16\n\t"
            "dsll32 %[b],%[b],0\n\t"
            "dsll %[c],%[c],16\n\t"
            "or %[a],%[a],%[b]\n\t"
            "or %[c],%[c],%[d]\n\t"
            "or %[result],%[a],%[c]\n\t"
            ".set pop\n\t"
            : [a] "=&r"(a), [b] "=&r"(b), [c] "=&r"(c), [d] "=&r"(d), [result] "=&r"(result)
            : [cols] "r"(columns), [src] "r"(source), [pal] "r"(palette)
            : "memory");
    return result & UINT64_C(0x7fff7fff7fff7fff);
#else
    uint64_t a = ki_group6_palette_byte(palette, source[columns[0]]) & 0x7fffu;
    uint64_t b = ki_group6_palette_byte(palette, source[columns[1]]) & 0x7fffu;
    uint64_t c = ki_group6_palette_byte(palette, source[columns[2]]) & 0x7fffu;
    uint64_t d = ki_group6_palette_byte(palette, source[columns[3]]) & 0x7fffu;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    return (a << 48) | (b << 32) | (c << 16) | d;
#else
    return (d << 48) | (c << 32) | (b << 16) | a;
#endif
#endif
}

/* Preserve the original BGR carry order. Swap the five-bit outer
 * channels around the packed addition while leaving green in place. */
static inline uint64_t ki_group6_swap_rb(uint64_t value) {
    uint64_t changed = (value ^ (value >> 10)) & UINT64_C(0x001f001f001f001f);
    return value ^ changed ^ (changed << 10);
}

static inline uint64_t ki_group6_add_quad_swap(uint64_t source, uint64_t rgba) {
    uint64_t dest = ki_group6_swap_rb((rgba >> 1) & UINT64_C(0x7fff7fff7fff7fff));
    uint64_t sum = source + dest;
    uint64_t carries = (source ^ dest ^ sum) & UINT64_C(0x8420842084208420);
    uint64_t color = (sum | (carries - (carries >> 5))) & UINT64_C(0x7fff7fff7fff7fff);
    return (ki_group6_swap_rb(color) << 1) | UINT64_C(0x0001000100010001);
}

static inline unsigned ki_group6_edge_one(unsigned c, unsigned rgba) {
    unsigned dest = (rgba >> 1) & 0x7fff;
    unsigned changed = (dest ^ (dest >> 10)) & 31;
    dest ^= changed ^ (changed << 10);
    unsigned sum = dest + c, carry = (dest ^ c ^ sum) & 0x8420;
    unsigned out = (sum | (carry - (carry >> 5))) & 0x7fff;
    changed = (out ^ (out >> 10)) & 31;
    out ^= changed ^ (changed << 10);
    return (out << 1) | 1;
}

static inline unsigned ki_group6_edge_pair(unsigned c, unsigned rgba) {
    unsigned dest = (rgba >> 1) & 0x7fff7fffu;
    unsigned changed = (dest ^ (dest >> 10)) & 0x001f001fu;
    dest ^= changed ^ (changed << 10);
    unsigned sum = dest + c, carry = (dest ^ c ^ sum) & 0x84208420u;
    unsigned out = (sum | (carry - (carry >> 5))) & 0x7fff7fffu;
    changed = (out ^ (out >> 10)) & 0x001f001fu;
    out ^= changed ^ (changed << 10);
    return (out << 1) | 0x00010001u;
}

static inline __attribute__((always_inline)) void
ki_group6_draw_mode(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                    const uint16_t *palette, const KiGroup6Frame *frame, bool flat_gather,
                    bool skip_white) {
    if (!frame->loaded || v->facing != 1 || !v->additive || KI_FX_BGR_SURFACE ||
        KI_FX_BGR15_SURFACE || ki_feedback_region_mode || v->scale_x <= 0 || v->scale_x > 4096 ||
        v->scale_y <= 0 || v->scale_y > 4096) {
        ki_hit_effect_draw_raw(pixels, v, raw, palette);
        return;
    }
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - frame->origin_x * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + frame->origin_y * v->scale_y;
    int x0 = xq >> 12, y = yq >> 12;
    int x_phase = xq & 4095;
    int y_phase = (yq & 4095) ^ 4095;
    int output_cols = (x_phase + GROUP6_WIDTH * v->scale_x) >> 12;
    int output_rows = GROUP6_HEIGHT * v->scale_y >> 12;
    int first = x0 < 0 ? -x0 : 0, last = x0 + output_cols > 320 ? 320 - x0 : output_cols;
    if (first >= last || y < 0 || y - output_rows >= 240) {
        return;
    }
    uint8_t columns[GROUP6_WIDTH], emitted[GROUP6_WIDTH + 1];
    int col = 0;
    unsigned phase = x_phase;
    if (!flat_gather) {
        emitted[0] = 0;
    }
    for (unsigned i = 0; i < GROUP6_WIDTH; ++i) {
        if (flat_gather) {
            /* An un-emitted column is overwritten on the next iteration.
             * Only entries before the final col will be sampled. */
            columns[col] = i;
            phase += v->scale_x;
            col += phase >> 12;
            phase &= 4095;
        } else {
            phase += v->scale_x;
            if (phase >= 4096) {
                phase -= 4096;
                columns[col++] = i;
            }
            emitted[i + 1] = col;
        }
    }
    /* For forward shrink, each emitted column has one source index. The
     * horizontal phase restarts at x0 for every row, so map it only once. */
    int source_y = -1;
    for (int row = 0; row < output_rows; ++row, --y) {
        while (y_phase < 4096) {
            y_phase += v->scale_y;
            ++source_y;
        }
        y_phase -= 4096;
        if (y >= 240) {
            continue;
        }
        if (y < 0) {
            break;
        }
        const uint8_t *source = frame->index[source_y];
        /* Advance the same DDA across the transparent margins without
         * visiting their output pixels. Interior holes still use indices. */
        unsigned source_left = frame->first[source_y];
        unsigned source_right = frame->last[source_y];
        int left = flat_gather ? (x_phase + source_left * v->scale_x) >> 12 : emitted[source_left];
        int right =
            flat_gather ? (x_phase + source_right * v->scale_x) >> 12 : emitted[source_right];
        if (left < first) {
            left = first;
        }
        if (right > last) {
            right = last;
        }
        if (left >= right) {
            continue;
        }
        uint16_t *dst = pixels + y * 320 + (x0 + left);
        if (frame->solid[source_y]) {
            while (left < right && ((uintptr_t)dst & (flat_gather ? 3 : 7))) {
                if (!skip_white || *dst != UINT16_MAX) {
                    *dst = flat_gather
                               ? ki_group6_edge_one(
                                     ki_group6_palette_byte(palette, source[columns[left]]), *dst)
                               : ki_scaled_add_one(
                                     ki_group6_palette_byte(palette, source[columns[left]]), *dst);
                }
                ++dst;
                ++left;
            }
            /* An aligned pair reaches the quad boundary in one blend. */
            if (flat_gather && left + 1 < right && ((uintptr_t)dst & 4)) {
                KiAdditivePair *pair = (KiAdditivePair *)dst;
                const uint32_t before = *pair;
                if (!skip_white || before != UINT32_MAX) {
                    const unsigned a =
                        ki_group6_palette_byte(palette, source[columns[left]]) & 32767;
                    const unsigned b =
                        ki_group6_palette_byte(palette, source[columns[left + 1]]) & 32767;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                    const unsigned packed = (a << 16) | b;
#else
                    const unsigned packed = (b << 16) | a;
#endif
                    *pair = ki_group6_edge_pair(packed, before);
                }
                left += 2;
                dst += 2;
            }
            for (; left + 3 < right; left += 4, dst += 4) {
                KiGroup6Quad *quad = (KiGroup6Quad *)dst;
                if (skip_white && *quad == UINT64_MAX) {
                    continue;
                }
                uint64_t packed;
                if (flat_gather) {
                    packed = ki_group6_gather4(source, columns + left, palette);
                } else {
                    uint64_t src0 =
                        ki_group6_palette_byte(palette, source[columns[left]]) & 0x7fffu;
                    uint64_t src1 =
                        ki_group6_palette_byte(palette, source[columns[left + 1]]) & 0x7fffu;
                    uint64_t src2 =
                        ki_group6_palette_byte(palette, source[columns[left + 2]]) & 0x7fffu;
                    uint64_t src3 =
                        ki_group6_palette_byte(palette, source[columns[left + 3]]) & 0x7fffu;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                    packed = (src0 << 48) | (src1 << 32) | (src2 << 16) | src3;
#else
                    packed = (src3 << 48) | (src2 << 32) | (src1 << 16) | src0;
#endif
                }
                *quad = flat_gather ? ki_group6_add_quad_swap(packed, *quad)
                                    : ki_group6_add_quad(packed, *quad);
            }
            for (; left + 1 < right; left += 2, dst += 2) {
                KiAdditivePair *pair = (KiAdditivePair *)dst;
                if (skip_white && *pair == UINT32_MAX) {
                    continue;
                }
                unsigned a = ki_group6_palette_byte(palette, source[columns[left]]);
                unsigned b = ki_group6_palette_byte(palette, source[columns[left + 1]]);
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                unsigned packed = ((a & 32767) << 16) | (b & 32767);
#else
                unsigned packed = ((b & 32767) << 16) | (a & 32767);
#endif
                *pair = flat_gather ? ki_group6_edge_pair(packed, *pair)
                                    : ki_scaled_add_pair_colors(packed, *pair);
            }
            if (left < right && (!skip_white || *dst != UINT16_MAX)) {
                *dst = flat_gather
                           ? ki_group6_edge_one(
                                 ki_group6_palette_byte(palette, source[columns[left]]), *dst)
                           : ki_scaled_add_one(
                                 ki_group6_palette_byte(palette, source[columns[left]]), *dst);
            }
            continue;
        }
        for (int x = left; x < right; ++x, ++dst) {
            unsigned index = source[columns[x]];
            if (index == UINT8_MAX || (skip_white && *dst == UINT16_MAX)) {
                continue; /* Palette index zero still draws. */
            }
            *dst = flat_gather ? ki_group6_edge_one(ki_group6_palette_byte(palette, index), *dst)
                               : ki_scaled_add_one(ki_group6_palette_byte(palette, index), *dst);
        }
    }
}

/* Keep the original C gather available for non-flat arenas. */
static inline void ki_group6_draw(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                                  const uint16_t *palette, const KiGroup6Frame *frame) {
    ki_group6_draw_mode(pixels, v, raw, palette, frame, false, false);
}

/* The brightest representable RGBA5551 pixel is unchanged by the
 * original packed-BGR addition. Its red, green and blue all stay 31
 * regardless of the lower-channel carries. Preserve original blending
 * for any word containing a pixel other than 0xffff. */
static bool group6_dense_impact;

static __attribute__((unused)) void ki_group6_draw_flat(uint16_t *pixels,
                                                        const KiHitEffectVisual *v,
                                                        const uint8_t *raw, const uint16_t *palette,
                                                        const KiGroup6Frame *frame) {
    if (group6_dense_impact) {
        ki_group6_draw_mode(pixels, v, raw, palette, frame, true, true);
    } else {
        ki_group6_draw_mode(pixels, v, raw, palette, frame, true, false);
    }
}

/* Use the source packet's constant-color runs for enlarged type-1 particles.
 * The loaded 40x39 shape bounds the clip and keeps the DDA in range. */
static __attribute__((noinline, unused)) bool
ki_group6_draw_large(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                     const uint16_t *palette, const KiGroup6Frame *shape) {
    const int scale = v->scale_x;
    if (scale <= 4096 || scale > (1 << 22) || scale != v->scale_y || !shape->loaded ||
        v->facing != 1 || !v->additive || KI_FX_BGR_SURFACE || KI_FX_BGR15_SURFACE ||
        ki_feedback_region_mode) {
        return false;
    }

    const int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - shape->origin_x * scale;
    const int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + shape->origin_y * scale;
    const int x0 = xq >> 12, y0 = yq >> 12;
    const int columns = ((xq & 4095) + GROUP6_WIDTH * scale) >> 12;
    const int rows = (GROUP6_HEIGHT * scale) >> 12;
    if (x0 >= 320 || x0 + columns <= 0 || y0 < 0 || y0 - rows >= 239) {
        return true;
    }

    const int first_row = y0 > 239 ? y0 - 239 : 0;
    const int past_row = y0 < rows ? y0 + 1 : rows;
    const int initial_x_phase = xq & 4095;
    /* Subtract the omitted output steps up front. The first DDA advance
     * still walks each skipped source row before selecting the visible row. */
    int phase_y = ((yq & 4095) ^ 4095) + 4096 - first_row * 4096;
    int y = y0 - first_row;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int output = first_row; output < past_row; ++output, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                phase_y += scale;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= 4095);
        }
        int x = x0, phase = initial_x_phase;
        const uint8_t *p = row;
        uint16_t *scanline = pixels + y * 320;
        while (p < end && x < 320) {
            phase += *p++ * scale;
            x += phase >> 12;
            phase &= 4095;
            while (p < end && x < 320) {
                const unsigned code = *p++;
                if (!code) {
                    break;
                }
                phase += ((code & 7) + 1) * scale;
                const int stop = x + (phase >> 12);
                phase &= 4095;
                const int first = x > 0 ? x : 0, last = stop < 320 ? stop : 320;
                x = stop;
                if (first >= last) {
                    continue;
                }
                const unsigned c = palette[code >> 3];
                const uint64_t packed = (c & 0x7fff) * UINT64_C(0x0001000100010001);
                uint16_t *dst = scanline + first;
                unsigned n = last - first;
                while (n && ((uintptr_t)dst & 7)) {
                    *dst = ki_scaled_add_one(c, *dst);
                    ++dst;
                    --n;
                }
                for (; n >= 4; n -= 4, dst += 4) {
                    KiGroup6Quad *quad = (KiGroup6Quad *)dst;
                    *quad = ki_group6_add_quad(packed, *quad);
                }
                for (; n; --n, ++dst) {
                    *dst = ki_scaled_add_one(c, *dst);
                }
            }
        }
    }
    return true;
}
