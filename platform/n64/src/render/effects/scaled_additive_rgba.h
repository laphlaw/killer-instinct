#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Exact packed-BGR saturation, performed on two RGBA5551 pixels at once.
 * Packed source lanes must have bit15 clear to prevent cross-lane carries. */
typedef uint32_t KiAdditivePair __attribute__((may_alias));

static inline uint32_t ki_scaled_add_pair_colors(uint32_t source, uint32_t rgba) {
    uint32_t d =
        ((rgba >> 11) & 0x001f001f) | ((rgba >> 1) & 0x03e003e0) | ((rgba & 0x003e003e) << 9);
    uint32_t sum = d + source;
    uint32_t carry = (source ^ d ^ sum) & 0x84208420u;
    uint32_t out = (sum | (carry - (carry >> 5))) & 0x7fff7fffu;
    return ((out & 0x001f001f) << 11) | ((out & 0x03e003e0) << 1) | ((out >> 9) & 0x003e003e) |
           0x00010001;
}

static inline uint32_t ki_scaled_add_pair(unsigned c, uint32_t rgba) {
    return ki_scaled_add_pair_colors((c & 0x7fff) * 0x10001u, rgba);
}

static inline uint16_t ki_scaled_add_one(unsigned c, uint16_t rgba) {
    unsigned d = ki_fx_bgr(rgba), sum = c + d, carry = (c ^ d ^ sum) & 0x8420;
    return ki_fx_rgba((sum | (carry - (carry >> 5))) & 0x7fff);
}

static inline bool ki_n64_additive_rect_supported_limit(const KiHitEffectVisual *v, int max_scale) {
    return v->additive && !KI_FX_BGR_SURFACE && !KI_FX_BGR15_SURFACE && !ki_feedback_region_mode &&
           (v->facing == 1 || v->facing == -1) && v->scale_x > 0 && v->scale_x <= max_scale &&
           v->scale_y > 0 && v->scale_y <= max_scale;
}

static inline bool ki_n64_additive_rect_supported(const KiHitEffectVisual *v) {
    return ki_n64_additive_rect_supported_limit(v, 8192);
}

/* Preserve source-row/DDA advancement, including invisible portions.
 * Flat callers specialize the loop at compile time for each facing. */
static inline __attribute__((always_inline)) void
ki_n64_additive_rect_kernel(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                            const uint16_t *palette, int left, int right, int bottom, int d,
                            bool short_runs, bool unity, bool inside) {
    int advances[8];
    if (short_runs && !unity) {
        for (int i = 0; i < 8; ++i) {
            advances[i] = (i + 1) * v->scale_x;
        }
    }
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    int height = ki_fx_le16(raw + 6);
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - d * ox * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    int x0 = xq >> 12, y = yq >> 12, px = (xq & 4095) ^ (d < 0 ? 4095 : 0);
    int rows = unity ? height : height * v->scale_y >> 12, py = ((yq & 4095) ^ 4095) + 4096;
    int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int output = 0; output < rows; ++output, --y) {
        if (unity) {
            row = next + 1;
            end = next + *next;
            next = end;
        } else {
            py -= 4096;
            if (py <= 4095) {
                do {
                    py += v->scale_y;
                    row = next + 1;
                    end = next + *next;
                    next = end;
                } while (py <= 4095);
            }
        }
        if ((unsigned)y >= 240 || y >= bottom) {
            continue;
        }
        int x = x0, phase = px;
        const uint8_t *p = row;
        while (p < end) {
            if (unity) {
                x += d * (*p++);
            } else {
                phase += *p++ * v->scale_x;
                x += d * (phase >> 12);
                phase &= 4095;
            }
            while (p < end) {
                unsigned code = *p++;
                if (!code) {
                    break;
                }
                unsigned c = palette[code >> 3];
                int n = (code & 7) + 1;
                if (!unity) {
                    phase += short_runs ? advances[code & 7] : n * v->scale_x;
                    n = phase >> 12;
                    phase &= 4095;
                }
                int endpoint = x + d * n;
                if (short_runs && n == 1) {
                    if (inside || (x >= lo && x < hi)) {
                        uint16_t *dst = pixels + y * 320 + x;
                        *dst = ki_scaled_add_one(c, *dst);
                    }
                    x = endpoint;
                    continue;
                }
                int first = d > 0 ? x : endpoint + 1, last = d > 0 ? endpoint : x + 1;
                x = endpoint;
                if (!inside) {
                    if (first < lo) {
                        first = lo;
                    }
                    if (last > hi) {
                        last = hi;
                    }
                }
                if (first >= last) {
                    continue;
                }
                uint16_t *dst = pixels + y * 320 + first;
                n = last - first;
                if (first & 1) {
                    *dst = ki_scaled_add_one(c, *dst);
                    ++dst;
                    --n;
                }
                for (; n >= 2; n -= 2, dst += 2) {
                    KiAdditivePair *pair = (KiAdditivePair *)dst;
                    *pair = ki_scaled_add_pair(c, *pair);
                }
                if (n) {
                    *dst = ki_scaled_add_one(c, *dst);
                }
            }
        }
    }
}

static inline __attribute__((always_inline)) void
ki_n64_additive_rect_spans(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                           const uint16_t *palette, int left, int right, int bottom, int facing,
                           bool short_runs, bool unity) {
    ki_n64_additive_rect_kernel(pixels, v, raw, palette, left, right, bottom, facing, short_runs,
                                unity, false);
}

/* Keep the glow painter out of the body painter's instruction working set.
 * Only the fighter painter calls it; other files include this header for the
 * kernels above. */
static __attribute__((noinline, unused)) void
ki_n64_additive_rect_draw(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                          const uint16_t *palette, int left, int right, int bottom) {
    if (ki_n64_additive_rect_supported(v)) {
        ki_n64_additive_rect_spans(pixels, v, raw, palette, left, right, bottom, v->facing, false,
                                   false);
    } else {
        ki_hit_effect_draw_rect_raw(pixels, v, raw, palette, left, right, bottom);
    }
}

static __attribute__((noinline, unused)) void
ki_n64_flat_additive_rect_limit(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                                const uint16_t *palette, int left, int right, int bottom,
                                int max_scale) {
    if (!ki_n64_additive_rect_supported_limit(v, max_scale)) {
        ki_hit_effect_draw_rect_raw(pixels, v, raw, palette, left, right, bottom);
    } else if (v->facing == 1) {
        ki_n64_additive_rect_spans(pixels, v, raw, palette, left, right, bottom, 1, true, false);
    } else {
        ki_n64_additive_rect_spans(pixels, v, raw, palette, left, right, bottom, -1, true, false);
    }
}

static inline void ki_n64_flat_additive_rect_draw(uint16_t *pixels, const KiHitEffectVisual *v,
                                                  const uint8_t *raw, const uint16_t *palette,
                                                  int left, int right, int bottom) {
    ki_n64_flat_additive_rect_limit(pixels, v, raw, palette, left, right, bottom, 8192);
}

/* Dense projectile rows contain many short runs. Map source endpoints to
 * clipped framebuffer columns once per pose, then reuse them for every row.
 * Callers select original groups whose runs fit their declared row widths. */
static inline __attribute__((always_inline)) void
ki_n64_additive_mapped_rows(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                            const uint16_t *palette, int left, int right, int direction) {
    const int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    const unsigned width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    const int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - direction * ox * v->scale_x;
    const int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    const int x = xq >> 12, phase = (xq & 4095) ^ (direction < 0 ? 4095 : 0);
    uint32_t colors[32];
    uint16_t edges[321];
    for (unsigned i = 0; i < 32; ++i) {
        colors[i] = (palette[i] & 0x7fff) * 0x10001u;
    }

    /* Mirrored spans begin just after their exclusive left endpoint. */
    int column =
        (direction < 0 ? x + 1 : x) * 4096 + direction * phase + (direction < 0 ? 4095 : 0);
    const int step = direction * v->scale_x;
    for (unsigned i = 0; i <= width; ++i, column += step) {
        const int px = column >> 12;
        edges[i] = px < left ? left : px > right ? right : px;
    }

    const int count = height * v->scale_y >> 12;
    int y = yq >> 12, vertical_phase = ((yq & 4095) ^ 4095) + 4096;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int output = 0; output < count && y >= 0; ++output, --y) {
        vertical_phase -= 4096;
        if (vertical_phase <= 4095) {
            do {
                vertical_phase += v->scale_y;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (vertical_phase <= 4095);
        }
        if (y >= 240) {
            continue;
        }
        uint16_t *destination = pixels + y * 320;
        unsigned source = 0;
        const uint8_t *p = row;
        while (p < end) {
            source += *p++;
            while (p < end) {
                const unsigned code = *p++;
                if (!code) {
                    break;
                }
                const int from = edges[source];
                source += (code & 7) + 1;
                const int to = edges[source];
                int first = direction > 0 ? from : to;
                const int last = direction > 0 ? to : from;
                if (first >= last) {
                    continue;
                }
                const uint32_t color = colors[code >> 3];
                if (last - first == 1) {
                    destination[first] = ki_scaled_add_one(color & 0x7fff, destination[first]);
                    continue;
                }
                if (first & 1) {
                    destination[first] = ki_scaled_add_one(color & 0x7fff, destination[first]);
                    ++first;
                }
                for (; first + 1 < last; first += 2) {
                    KiAdditivePair *pair = (KiAdditivePair *)(destination + first);
                    *pair = ki_scaled_add_pair_colors(color, *pair);
                }
                if (first < last) {
                    destination[first] = ki_scaled_add_one(color & 0x7fff, destination[first]);
                }
            }
        }
    }
}

static __attribute__((noinline, unused)) bool
ki_n64_additive_rect_mapped(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                            const uint16_t *palette, int left, int right) {
    if (!ki_n64_additive_rect_supported(v) || ki_fx_le16(raw + 4) > 320) {
        return false;
    }
    if (left < 0) {
        left = 0;
    }
    if (right > 320) {
        right = 320;
    }
    if (left >= right) {
        return true;
    }
    if (v->facing == 1) {
        ki_n64_additive_mapped_rows(pixels, v, raw, palette, left, right, 1);
    } else {
        ki_n64_additive_mapped_rows(pixels, v, raw, palette, left, right, -1);
    }
    return true;
}

/* A 1:1 step emits the declared source length independent of DDA phase.
 * Leave the original flat painter in charge of every other shape or surface. */
static __attribute__((noinline, unused)) void
ki_n64_flat_glow_unity(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                       const uint16_t *palette, int left, int right, int bottom) {
    if (v->scale_x != 4096 || v->scale_y != 4096 || !ki_n64_additive_rect_supported(v)) {
        ki_n64_flat_additive_rect_draw(pixels, v, raw, palette, left, right, bottom);
        return;
    }

    /* A retained fighter glow's row packets fit its declared width. If the
     * full pose fits the clip rectangle, the painter can skip per-run clips. */
    const int width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    const int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    const int x = (((v->screen_x_q16 >> 8) + 128) >> 8) - v->facing * ox;
    const int y = (((v->screen_y_q16 >> 8) + 128) >> 8) + oy;
    const int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
    const bool inside_y = y < 240 && y < bottom && y >= height - 1;
    if (v->facing == 1) {
        if (inside_y && x >= lo && x + width <= hi) {
            ki_n64_additive_rect_kernel(pixels, v, raw, palette, left, right, bottom, 1, true, true,
                                        true);
        } else {
            ki_n64_additive_rect_spans(pixels, v, raw, palette, left, right, bottom, 1, true, true);
        }
    } else {
        if (inside_y && x < hi && x - width >= lo - 1) {
            ki_n64_additive_rect_kernel(pixels, v, raw, palette, left, right, bottom, -1, true,
                                        true, true);
        } else {
            ki_n64_additive_rect_spans(pixels, v, raw, palette, left, right, bottom, -1, true,
                                       true);
        }
    }
}

/* Callers select source groups whose runs fit the declared row width.
 * Keep the clipped painter for sprites that can reach a framebuffer edge. */
static __attribute__((noinline, unused)) bool
ki_n64_additive_rect_inside(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                            const uint16_t *palette, int left, int right) {
    if (!ki_n64_additive_rect_supported(v)) {
        return false;
    }
    const int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    const int width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    const int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - v->facing * ox * v->scale_x;
    const int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    const int x = xq >> 12, y = yq >> 12;
    const int phase = (xq & 4095) ^ (v->facing < 0 ? 4095 : 0);
    const int cols = (phase + width * v->scale_x) >> 12, rows = height * v->scale_y >> 12;
    const int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
    if (y >= 240 || y < rows - 1 || cols <= 0 || rows <= 0) {
        return false;
    }
    if (v->facing > 0) {
        if (x < lo || x + cols > hi) {
            return false;
        }
        ki_n64_additive_rect_kernel(pixels, v, raw, palette, left, right, 240, 1, true, false,
                                    true);
    } else {
        if (x >= hi || x - cols < lo - 1) {
            return false;
        }
        ki_n64_additive_rect_kernel(pixels, v, raw, palette, left, right, 240, -1, true, false,
                                    true);
    }
    return true;
}
