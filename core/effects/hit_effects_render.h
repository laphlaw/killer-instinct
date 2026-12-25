/* The software drawing routines behind hit effects: decoding effect sprites
 * and blending them into 15-bit rows, as the arcade does. */

#ifndef KI_HIT_EFFECTS_RENDER_H
#define KI_HIT_EFFECTS_RENDER_H
#include <stdint.h>
#include "core/render_rows.h"
#ifndef KI_PRESENTATION_ROW_CLIP
#define KI_PRESENTATION_ROW_CLIP 0
#endif
#ifndef KI_FX_PIXEL_VISIBLE
#define KI_FX_PIXEL_VISIBLE(x, y) 1
#endif
/* Faster equivalents: unscaled runs inside the screen are written directly, and scaled
 * runs are skipped or written directly on a 15-bit surface. */
#ifndef KI_FX_DIRECT_UNSCALED_RUNS
#define KI_FX_DIRECT_UNSCALED_RUNS 0
#endif
#ifndef KI_FX_DIRECT_SCALED_RUNS
#define KI_FX_DIRECT_SCALED_RUNS 0
#endif
/* Leave out the _format functions, which choose RGBA for each call. */
#ifndef KI_FX_SURFACE_ONLY
#define KI_FX_SURFACE_ONLY 0
#endif
#if KI_FX_SURFACE_ONLY
#define KI_FX_FORMAT_PARAMETER
#define KI_FX_FORMAT_ARGUMENT
#define KI_FX_FORMAT_RGBA 0
#define ki_fx_pixel_format ki_fx_pixel
#define ki_fx_bounded_pixel_format ki_fx_bounded_pixel
#define ki_hit_effect_draw_rect_format ki_hit_effect_draw_rect_raw
#else
#define KI_FX_FORMAT_PARAMETER , int rgba
#define KI_FX_FORMAT_ARGUMENT , rgba
#define KI_FX_FORMAT_RGBA rgba
#endif
#ifndef KI_FX_LINEAR_WRAP_RIGHT
#define KI_FX_LINEAR_WRAP_RIGHT 320
#endif
typedef struct {
    int32_t screen_x_q16, screen_y_q16;
    int32_t scale_x, scale_y;
    int facing;
    unsigned additive;
} KiHitEffectVisual;

static inline unsigned ki_fx_le16(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8;
}

/* Projected scenes retain original BGR555 until final host conversion. The
 * ordinary fighter/effect surface remains RGBA5551 by default. All sampling,
 * run/clipping and blending rules below are shared between both surfaces. */
#ifndef KI_FX_BGR_SURFACE
#define KI_FX_BGR_SURFACE 0
#endif
#ifndef KI_FX_BGR15_SURFACE
#define KI_FX_BGR15_SURFACE 0
#endif
static inline unsigned ki_fx_rgba_to_bgr(unsigned p) {
    return ((p >> 11) & 31) | ((p >> 1) & 992) | ((p & 62) << 9);
}

static inline unsigned ki_fx_bgr(unsigned p) {
    if (KI_FX_BGR_SURFACE) {
        return p;
    }
    if (KI_FX_BGR15_SURFACE) {
        return p & 0x7fff;
    }
    return ki_fx_rgba_to_bgr(p);
}

static inline unsigned ki_fx_bgr_to_rgba(unsigned p) {
    return ((p & 31) << 11) | ((p & 992) << 1) | ((p >> 9) & 62) | 1;
}

static inline unsigned ki_fx_rgba(unsigned p) {
    if (KI_FX_BGR_SURFACE) {
        return p;
    }
    if (KI_FX_BGR15_SURFACE) {
        return p & 0x7fff;
    }
    return ki_fx_bgr_to_rgba(p);
}

static inline unsigned ki_fx_blend(unsigned s, unsigned d, unsigned a) {
    if (a == 1) {
        return ((s & 0x739c) >> 2) + d - ((d & 0x739c) >> 2);
    }
    if (a == 2) {
        return ((s & 0x7bde) + (d & 0x7bde)) >> 1;
    }
    if (a == 3) {
        return s - ((s & 0x739c) >> 2) + ((d & 0x739c) >> 2);
    }
    return s;
}

static inline void ki_fx_pixel_format(uint16_t *p, int x, int y, unsigned c, unsigned alpha,
                                      unsigned add KI_FX_FORMAT_PARAMETER) {
    if ((unsigned)x >= 320 || (unsigned)y >= 240 || !ki_feedback_region_row(y) ||
        !KI_FX_PIXEL_VISIBLE(x, y)) {
        return;
    }
    unsigned d = KI_FX_FORMAT_RGBA ? ki_fx_rgba_to_bgr(p[y * 320 + x]) : ki_fx_bgr(p[y * 320 + x]);
    if (add) {
        unsigned sum = c + d, carry = ((c ^ d) ^ sum) &
                                      0x8420; /* 11934..1195c stores the whole SH result, with
                                               * bit 15. RGBA conversion uses only the 15 color
                                               * bits; BGR buffers keep bit 15, as in the arcade. */
        c = (sum | (carry - (carry >> 5))) & (KI_FX_BGR_SURFACE ? 0xffffu : 0x7fffu);
    } else if (alpha != 4) {
        c = ki_fx_blend(c, d, alpha);
    }
    p[y * 320 + x] = KI_FX_FORMAT_RGBA ? ki_fx_bgr_to_rgba(c) : ki_fx_rgba(c);
}

/* Integer DDA and antialiased-run semantics of original 0x880107a8,
 * 0x88011a98 (enlarge), 0x88012044 (shrink), and 0x8801180c (additive). */
static inline void ki_fx_bounded_pixel_format(uint16_t *p, int x, int y, unsigned c, unsigned alpha,
                                              unsigned add, int left,
                                              int right KI_FX_FORMAT_PARAMETER) {
    if (x >= left && x < right) {
        ki_fx_pixel_format(p, x, y, c, alpha, add KI_FX_FORMAT_ARGUMENT);
    }
}

#if !KI_FX_SURFACE_ONLY
static inline void ki_fx_pixel(uint16_t *p, int x, int y, unsigned c, unsigned alpha,
                               unsigned add) {
    ki_fx_pixel_format(p, x, y, c, alpha, add, 0);
}

static inline void ki_fx_bounded_pixel(uint16_t *p, int x, int y, unsigned c, unsigned alpha,
                                       unsigned add, int left, int right) {
    ki_fx_bounded_pixel_format(p, x, y, c, alpha, add, left, right, 0);
}
#endif

/* An additive span of n pixels from x. Keep the complete span advance,
 * including every offscreen pixel; only its intersection with both clip
 * rectangles can modify the canvas. */
static inline __attribute__((always_inline)) void
ki_fx_additive_span(uint16_t *pixels, int x, int y, unsigned c, unsigned n, int d, int left,
                    int right KI_FX_FORMAT_PARAMETER) {
    /* Wide intermediates avoid introducing overflow in clipping arithmetic. */
    int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
    int64_t first = 0, last = n, start = x;
    if (d > 0) {
        if ((int64_t)lo - start > first) {
            first = (int64_t)lo - start;
        }
        if ((int64_t)hi - start < last) {
            last = (int64_t)hi - start;
        }
    } else {
        if (start - hi + 1 > first) {
            first = start - hi + 1;
        }
        if (start - lo + 1 < last) {
            last = start - lo + 1;
        }
    }
    for (int64_t j = first; j < last; ++j) {
        ki_fx_pixel_format(pixels, (int)(start + d * j), y, c, 4, 1 KI_FX_FORMAT_ARGUMENT);
    }
}

/* The leading edge blend before a scaled run's first pixel. 11fa0/11b58 and
 * shrink 1221c/12334 write the preceding linear address without an x clip. */
static inline __attribute__((always_inline)) void
ki_fx_leading_edge(uint16_t *pixels, const KiHitEffectVisual *v, int x, int y, int d, unsigned c,
                   unsigned flags, int left, int right KI_FX_FORMAT_PARAMETER) {
    int edge_x = x - d, edge_y = y;
    /* 11fa0/11b58 writes the preceding address without an x clip. A
     * mirrored run at319 blends address320, the next framebuffer row. */
    if (!KI_PRESENTATION_ROW_CLIP && v->scale_x > 4096 && edge_x == 320) {
        edge_x = 0;
        ++edge_y;
    }
    /* Shrink1221c/12334 likewise writes the preceding linear address:
     * x0 can blend column319 of the previous row, or mirrored319 the next.
     */
    int wrapped_left = 0;
    if (!KI_PRESENTATION_ROW_CLIP && v->scale_x <= 4096 && left == 0 &&
        right == KI_FX_LINEAR_WRAP_RIGHT) {
        if (edge_x == -1) {
            edge_x = 319;
            --edge_y;
            wrapped_left = 1;
        } else if (edge_x == 320) {
            edge_x = 0;
            ++edge_y;
        }
    }
    if (wrapped_left) {
        ki_fx_pixel_format(pixels, edge_x, edge_y, c, (flags >> 1) & 3, 0 KI_FX_FORMAT_ARGUMENT);
    } else {
        ki_fx_bounded_pixel_format(pixels, edge_x, edge_y, c, (flags >> 1) & 3, 0, left,
                                   right KI_FX_FORMAT_ARGUMENT);
    }
}

/* An unscaled run wholly inside the screen, written directly with its leading
 * edge blend. Returns the run's last color for the trailing blend. */
static inline __attribute__((always_inline)) unsigned
ki_fx_unscaled_run(uint16_t *pixels, const uint16_t *palette, const uint8_t *p, unsigned n,
                   unsigned flags, int x, int y, int d, int clipped_start, int left, int right) {
    unsigned c = palette[p[0] >> 1];
    if (!clipped_start && ((flags >> 1) & 3)) {
        ki_fx_bounded_pixel(pixels, x - d, y, c, (flags >> 1) & 3, 0, left, right);
    }
    uint16_t *dst = pixels + y * 320 + x;
    for (unsigned j = 0; j < n; ++j) {
        *dst = ki_fx_rgba(palette[p[j] >> 1]);
        if (j + 1 < n) {
            dst += d;
        }
    }
    return palette[p[n - 1] >> 1];
}

static inline void ki_hit_effect_draw_rect_format(uint16_t *pixels, const KiHitEffectVisual *v,
                                                  const uint8_t *raw, const uint16_t *palette,
                                                  int left, int right,
                                                  int bottom KI_FX_FORMAT_PARAMETER) {
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2),
        height = ki_fx_le16(raw + 6), d = v->facing;
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - d * ox * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    int y = yq >> 12, x0 = xq >> 12, phase_x = (xq & 4095) ^ (d < 0 ? 4095 : 0);
    int rows = height * v->scale_y >> 12, phase_y = (yq & 4095) ^ 4095;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    phase_y += 4096;
    for (int output = 0; output < rows; ++output, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                phase_y += v->scale_y;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= (v->additive || v->scale_x < 4096 ? 4095 : d * 2));
        }
        /*10898..108cc clips rows before the raw run dispatcher. */
        if ((bottom < 240 && y >= bottom) || !ki_feedback_region_dispatch(y)) {
            continue;
        }
        /* Additive pixels never use the ordinary body's adjacent-row edge writes.
         * Advance the original source/DDA above, then omit wholly invisible rows. */
        if (v->additive && (unsigned)y >= 240) {
            continue;
        }
        int x = x0, phase = phase_x;
        const uint8_t *p = row;
        while (p < end) {
            if (v->additive) {
                unsigned skip = *p++;
                phase += skip * v->scale_x;
                x += d * (phase >> 12);
                phase &= 4095;
                while (p < end) {
                    unsigned code = *p++;
                    if (!code) {
                        break;
                    }
                    unsigned c = palette[code >> 3];
                    phase += ((code & 7) + 1) * v->scale_x;
                    unsigned n = phase >> 12;
                    phase &= 4095;
                    if (d != 1 && d != -1) {
                        while (n--) {
                            ki_fx_bounded_pixel_format(pixels, x, y, c, 4, 1, left,
                                                       right KI_FX_FORMAT_ARGUMENT);
                            x += d;
                        }
                        continue;
                    }
                    ki_fx_additive_span(pixels, x, y, c, n, d, left, right KI_FX_FORMAT_ARGUMENT);
                    x = (int)((int64_t)x + (int64_t)d * n);
                }
            } else {
                unsigned flags = p[0], skip = p[1], n = p[2];
                p += 3;
                phase += skip * v->scale_x;
                x += d * (phase >> 12);
                phase &= 4095;
                unsigned last = 0;
                int emitted = 0;
                /* Enlarge clipping 11e58/11f80 bypasses the flags>>2 instruction when
                 * the run begins outside the near edge. Its trailing blend therefore
                 * retains the original flags, including this visible arcade quirk. */
                /* Unscaled clipped runs (112d4–11348) also end before the far
                 * boundary blend; an x-only mask incorrectly colors the cut edge. */
                int width = ki_fx_le16(raw + 4) * v->scale_x >> 12;
                int clip_runs = v->scale_x != 4096 || (left || right != KI_FX_LINEAR_WRAP_RIGHT) ||
                                (d > 0 ? (x0 < left || x0 + width > right)
                                       : (x0 >= right || x0 - width < left));
                int clipped_start = clip_runs && (d < 0 ? x >= right : x <= left), clipped_end = 0;
                int endpoint = x + d * ((phase + n * v->scale_x) >> 12);
                /* 1103c–11088/11308: an unscaled run ending exactly at the near
                 * clip boundary is wholly skipped, including its trailing edge. */
                if (v->scale_x == 4096 && clip_runs &&
                    (d > 0 ? endpoint <= left : endpoint >= right)) {
                    x = endpoint;
                    p += n;
                    continue;
                }
#if KI_FX_DIRECT_SCALED_RUNS
                if (v->scale_x > 0 && v->scale_x <= 1048576 && v->scale_x != 4096 && clip_runs &&
                    ((d == 1 && x < left && endpoint < left) ||
                     (d == -1 && x >= right && endpoint > right))) {
                    phase = (phase + n * v->scale_x) & 4095;
                    x = endpoint;
                    p += n;
                    continue;
                }
#endif
                int clipped_run =
                    clip_runs && (clipped_start || (d < 0 ? endpoint < left : endpoint >= right));
#if KI_FX_DIRECT_SCALED_RUNS
                int direct_run = !ki_feedback_region_mode && !clipped_run && (unsigned)y < 240 &&
                                 left == 0 && right == 320 && v->scale_x > 0 &&
                                 v->scale_x <= 1048576 && x >= 0 && x < 320 &&
                                 (d == 1 ? (endpoint >= x && endpoint <= 320)
                                         : (d == -1 && endpoint <= x && endpoint >= -1));
#endif
                if (clip_runs &&
                    (d < 0 ? (v->scale_x < 4096 ? x < left : x <= left) : x >= right)) {
                    break;
                }
                if (KI_FX_DIRECT_UNSCALED_RUNS && v->scale_x == 4096 && (d == 1 || d == -1) &&
                    !clipped_run && (unsigned)y < 240 && ki_feedback_region_row(y) && x > 0 &&
                    x < 319 && endpoint > 0 && endpoint < 319) {
                    last = ki_fx_unscaled_run(pixels, palette, p, n, flags, x, y, d, clipped_start,
                                              left, right);
                    emitted = 1;
                    x = endpoint;
                } else {
                    for (unsigned j = 0; j < n; ++j) {
                        unsigned c = palette[p[j] >> 1];
                        phase += v->scale_x;
                        unsigned count = phase >> 12;
                        phase &= 4095;
                        if (!count) {
                            continue;
                        }
                        /* Shrink12200/12318 shifts flags only when its first emitted pixel is
                         * inside the near boundary. An entirely skipped prefix retains flags
                         * for the trailing blend, just like the enlarge clipped-run branch. */
                        if (!emitted && v->scale_x < 4096) {
                            clipped_start = d < 0 ? x >= right : x < left;
                        }
                        if (!emitted && !clipped_start && ((flags >> 1) & 3)) {
                            ki_fx_leading_edge(pixels, v, x, y, d, c, flags, left,
                                               right KI_FX_FORMAT_ARGUMENT);
                        }
                        emitted = 1;
                        last = c;
#if KI_FX_DIRECT_SCALED_RUNS
                        if (direct_run) {
                            uint16_t color = ki_fx_rgba(c);
                            uint16_t *out = pixels + y * 320;
                            if (d > 0) {
                                while (count--) {
                                    out[x++] = color;
                                }
                            } else {
                                while (count--) {
                                    out[x--] = color;
                                }
                            }
                        } else
#endif
                            while (count--) {
                                /* Unscaled mirrored clipping (11310/112a0) starts at the row-end
                                 * address itself. Its first opaque pixel can therefore land at
                                 * x320, which is column0 of the next row in the linear framebuffer.
                                 */
                                if (!KI_PRESENTATION_ROW_CLIP && v->scale_x == 4096 && d < 0 &&
                                    x == 320 && left == 0 && right == 320) {
                                    ki_fx_pixel_format(pixels, 0, y + 1, c, 4,
                                                       0 KI_FX_FORMAT_ARGUMENT);
                                } else {
                                    ki_fx_bounded_pixel_format(pixels, x, y, c, 4, 0, left,
                                                               right KI_FX_FORMAT_ARGUMENT);
                                }
                                x += d;
                                /* Shrink12238/12350 ends the row immediately after the far edge:
                                 * otherwise a later outside run can blend back onto column319. */
                                if (clipped_run &&
                                    (d < 0 ? (v->scale_x < 4096 ? x < left : x == left)
                                           : x == right)) {
                                    clipped_end = 1;
                                    break;
                                }
                            }
                        if (clipped_end) {
                            break;
                        }
                    }
                }
                if (clipped_end) {
                    break; /* 11eb8/11fe0 ends the row before trailing blend. */
                }
                unsigned trailing = (flags >> (clipped_start && v->scale_x != 4096 ? 2 : 4)) & 3;
                if (emitted && trailing) {
                    ki_fx_bounded_pixel_format(pixels, x, y, last, trailing, 0, left,
                                               right KI_FX_FORMAT_ARGUMENT);
                }
                p += n;
            }
        }
    }
}

#if !KI_FX_SURFACE_ONLY
static inline void ki_hit_effect_draw_rect_raw(uint16_t *p, const KiHitEffectVisual *v,
                                               const uint8_t *r, const uint16_t *pal, int l,
                                               int right, int bottom) {
    ki_hit_effect_draw_rect_format(p, v, r, pal, l, right, bottom, 0);
}
#endif

static inline void ki_hit_effect_draw_bounds_raw(uint16_t *p, const KiHitEffectVisual *v,
                                                 const uint8_t *r, const uint16_t *pal, int l,
                                                 int right) {
    ki_hit_effect_draw_rect_raw(p, v, r, pal, l, right, 240);
}

static inline void ki_hit_effect_draw_raw(uint16_t *p, const KiHitEffectVisual *v, const uint8_t *r,
                                          const uint16_t *pal) {
    ki_hit_effect_draw_bounds_raw(p, v, r, pal, 0, 320);
}
#endif
