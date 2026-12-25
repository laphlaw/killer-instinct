#pragma once

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    KI_SCALED_SPRITE_UNCHECKED,
    KI_SCALED_SPRITE_VALID,
    KI_SCALED_SPRITE_UNSUPPORTED,
} KiScaledSpriteFrame;

static bool ki_scaled_sprite_rows_valid(const uint8_t *raw, size_t bytes, unsigned width,
                                        unsigned height) {
    const uint8_t *row = raw + 8;
    size_t remaining = bytes - 8;
    for (unsigned y = 0; y < height; ++y) {
        if (!remaining || !*row || *row > remaining) {
            return false;
        }
        const uint8_t *end = row + *row;
        remaining -= *row;
        unsigned x = 0;
        for (const uint8_t *p = row + 1; p < end;) {
            if (end - p < 3) {
                return false;
            }
            x += p[1] + p[2];
            unsigned count = p[2];
            p += 3;
            if (x > width || (size_t)(end - p) < count) {
                return false;
            }
            p += count;
        }
        row = end;
    }
    return true;
}

static bool ki_scaled_sprite_frame_valid(const uint8_t *raw, size_t bytes, unsigned width,
                                         unsigned height, KiScaledSpriteFrame *frame) {
    if (*frame == KI_SCALED_SPRITE_UNCHECKED) {
        *frame = bytes >= 8 && ki_scaled_sprite_rows_valid(raw, bytes, width, height)
                     ? KI_SCALED_SPRITE_VALID
                     : KI_SCALED_SPRITE_UNSUPPORTED;
    }
    return *frame == KI_SCALED_SPRITE_VALID;
}

/* Preserve the arcade's clipping/blend decisions, then copy the visible
 * interior through the same sample map as an entirely on-screen run. */
static inline bool ki_scaled_sprite_boundary_run(uint16_t *pixels, const KiHitEffectVisual *v,
                                                 const uint8_t *p, const uint16_t *palette,
                                                 const uint16_t *display, const uint8_t *samples,
                                                 unsigned col, unsigned first, unsigned last,
                                                 unsigned width, int x0, int y, int left,
                                                 int right) {
    unsigned flags = p[0];
    p += 3;
    int d = v->facing, x = x0 + d * (int)first, endpoint = x0 + d * (int)last;
    int clip_runs = v->scale_x != 4096 || (left || right != KI_FX_LINEAR_WRAP_RIGHT) ||
                    (d > 0 ? (x0 < left || x0 + (int)(width * v->scale_x >> 12) > right)
                           : (x0 >= right || x0 - (int)(width * v->scale_x >> 12) < left));
    int clipped_start = clip_runs && (d < 0 ? x >= right : x <= left);
    if (v->scale_x == 4096 && clip_runs && (d > 0 ? endpoint <= left : endpoint >= right)) {
        return false;
    }
    int clipped_run = clip_runs && (clipped_start || (d < 0 ? endpoint < left : endpoint >= right));
    if (clip_runs && (d < 0 ? (v->scale_x < 4096 ? x < left : x <= left) : x >= right)) {
        return true;
    }
    if (first == last) {
        return false;
    }
    if (v->scale_x < 4096) {
        clipped_start = d < 0 ? x >= right : x < left;
    }
    if (!clipped_start && ((flags >> 1) & 3)) {
        int edge_x = x - d, edge_y = y;
        if (!KI_PRESENTATION_ROW_CLIP && v->scale_x > 4096 && edge_x == 320) {
            edge_x = 0;
            ++edge_y;
        }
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
        unsigned c = palette[p[samples[first] - col] >> 1];
        if (wrapped_left) {
            ki_fx_pixel(pixels, edge_x, edge_y, c, (flags >> 1) & 3, 0);
        } else {
            ki_fx_bounded_pixel(pixels, edge_x, edge_y, c, (flags >> 1) & 3, 0, left, right);
        }
    }
    unsigned used = last - first;
    bool ended = false;
    if (clipped_run) {
        int stop = d > 0 ? right - x : (v->scale_x < 4096 ? x - left + 1 : x - left);
        if (stop > 0 && (unsigned)stop <= used) {
            used = stop;
            ended = true;
        }
    }
    /* The original unscaled mirrored body can write column320 into the
     * next row. This is a body write, independent of edge antialiasing. */
    if (!KI_PRESENTATION_ROW_CLIP && v->scale_x == 4096 && d < 0 && left == 0 && right == 320 &&
        x >= 320 && (unsigned)(x - 320) < used) {
        ki_fx_pixel(pixels, 0, y + 1, palette[p[samples[first + x - 320] - col] >> 1], 4, 0);
    }
    if ((unsigned)y < 240) {
        int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
        int begin = d > 0 ? lo - x : x - hi + 1, end = d > 0 ? hi - x : x - lo + 1;
        if (begin < 0) {
            begin = 0;
        }
        if (end > (int)used) {
            end = used;
        }
        if (begin < end) {
            uint16_t *dest = pixels + y * 320 + x + d * begin;
            unsigned i = first + begin, limit = first + end;
            for (; i + 1 < limit; i += 2) {
                dest[0] = display[p[samples[i] - col] >> 1];
                dest[d] = display[p[samples[i + 1] - col] >> 1];
                dest += d * 2;
            }
            if (i < limit) {
                *dest = display[p[samples[i] - col] >> 1];
            }
        }
    }
    if (ended) {
        return true;
    }
    unsigned trailing = (flags >> (clipped_start && v->scale_x != 4096 ? 2 : 4)) & 3;
    if (trailing) {
        ki_fx_bounded_pixel(pixels, endpoint, y, palette[p[samples[last - 1] - col] >> 1], trailing,
                            0, left, right);
    }
    return false;
}

/* One sample map for every row. Bound its size even when a caller admits
 * more than two output pixels per source column. */
/* Keep this exceptional path out of the hot fighter routine. */
static __attribute__((noinline)) bool
ki_draw_scaled_sprite_clipped(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                              size_t bytes, const uint16_t *palette, int left, int right,
                              int bottom, KiScaledSpriteFrame *frame) {
    if (bytes < 8 || *frame == KI_SCALED_SPRITE_UNSUPPORTED) {
        return false;
    }
    int direction = v->facing;
    unsigned width = ki_fx_le16(raw + 4);
    int height = ki_fx_le16(raw + 6);
    uint8_t samples[512];
    if (v->additive || ki_feedback_region_mode || (direction != 1 && direction != -1) || !width ||
        width > 256 || v->scale_x <= 0 || v->scale_x > 32768 || v->scale_y <= 0 ||
        v->scale_y > 32768 || width * (unsigned)v->scale_x > sizeof(samples) * 4096) {
        return false;
    }
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - direction * ox * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    int x0 = xq >> 12, y = yq >> 12;
    int rows = height * v->scale_y >> 12;
    unsigned phase_x = (xq & 4095) ^ (direction < 0 ? 4095 : 0);
    int endpoint = x0 + direction * (int)((phase_x + width * v->scale_x) >> 12);
    int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
    bool interior = x0 > lo && x0 < hi - 1 && endpoint > lo && endpoint < hi - 1;
    if (rows <= 0) {
        return false;
    }
    if (!ki_scaled_sprite_frame_valid(raw, bytes, width, height, frame)) {
        return false;
    }

    uint16_t display[128], advance[257];
    for (unsigned i = 0; i < 128; ++i) {
        display[i] = ki_fx_rgba(palette[i]);
    }
    unsigned emitted = 0;
    for (unsigned col = 0; col < width; ++col) {
        advance[col] = emitted;
        phase_x += v->scale_x;
        unsigned count = phase_x >> 12;
        phase_x &= 4095;
        while (count--) {
            samples[emitted++] = col;
        }
    }
    advance[width] = emitted;

    int phase_y = ((yq & 4095) ^ 4095) + 4096;
    int limit_y = v->scale_x < 4096 ? 4095 : direction * 2;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int i = 0; i < rows; ++i, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                phase_y += v->scale_y;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= limit_y);
        }
        /* Keep DDA source-row advancement even when no pixels are visible.
         * Rows -1 and 240 can still blend a wrapped edge into the framebuffer. */
        if ((bottom < 240 && y >= bottom) || y < -1 || y > 240) {
            continue;
        }
        unsigned col = 0;
        for (const uint8_t *p = row; p < end;) {
            unsigned flags = p[0], count = p[2];
            const uint8_t *run = p;
            col += p[1];
            p += 3;
            unsigned first = advance[col], last = advance[col + count];
            int run_x = x0 + direction * (int)first;
            int run_end = x0 + direction * (int)last;
            if ((unsigned)y >= 240 || (!interior && (run_x <= lo || run_x >= hi - 1 ||
                                                     run_end <= lo || run_end >= hi - 1))) {
                if (ki_scaled_sprite_boundary_run(pixels, v, run, palette, display, samples, col,
                                                  first, last, width, x0, y, left, right)) {
                    break;
                }
            } else if (first != last) {
                int x = x0 + direction * (int)first;
                unsigned leading = (flags >> 1) & 3;
                if (leading) {
                    ki_fx_pixel(pixels, x - direction, y, palette[p[samples[first] - col] >> 1],
                                leading, 0);
                }
                uint16_t *dest = pixels + y * 320 + x;
                if (last - first == count) {
                    /* With scale <=2, equal source/output counts prove every
                     * source column in this run emits exactly one pixel. */
                    unsigned j = 0;
                    for (; j + 1 < count; j += 2) {
                        dest[0] = display[p[j] >> 1];
                        dest[direction] = display[p[j + 1] >> 1];
                        dest += direction * 2;
                    }
                    if (j < count) {
                        *dest = display[p[j] >> 1];
                    }
                } else {
                    unsigned sample = first;
                    for (; sample + 1 < last; sample += 2) {
                        dest[0] = display[p[samples[sample] - col] >> 1];
                        dest[direction] = display[p[samples[sample + 1] - col] >> 1];
                        dest += direction * 2;
                    }
                    if (sample < last) {
                        *dest = display[p[samples[sample] - col] >> 1];
                    }
                }
                unsigned trailing = (flags >> 4) & 3;
                if (trailing) {
                    x = x0 + direction * (int)last;
                    ki_fx_pixel(pixels, x, y, palette[p[samples[last - 1] - col] >> 1], trailing,
                                0);
                }
            }
            col += count;
            p += count;
        }
    }
    return true;
}

/* The whole-sprite guard proves both edge addresses inside the frame. */
static inline void ki_scaled_sprite_native_edge(uint16_t *dst, unsigned color, unsigned alpha) {
    unsigned old = *dst & 0xfffeu;
    color &= 0xfffeu;
    if (alpha == 1) {
        color = ((color & 0xe738u) >> 2) + old - ((old & 0xe738u) >> 2);
    } else if (alpha == 2) {
        color = ((color & 0xf7bcu) + (old & 0xf7bcu)) >> 1;
    } else {
        color = color - ((color & 0xe738u) >> 2) + ((old & 0xe738u) >> 2);
    }
    *dst = color | 1u;
}

/* The source-column advance is independent of the row's transparent runs. */
static inline __attribute__((always_inline)) bool
ki_draw_scaled_sprite_unclipped_mode(uint16_t *pixels, const KiHitEffectVisual *v,
                                     const uint8_t *raw, size_t bytes, const uint16_t *palette,
                                     int left, int right, int bottom, KiScaledSpriteFrame *frame,
                                     bool native_edges) {
    if (bytes < 8 || *frame == KI_SCALED_SPRITE_UNSUPPORTED) {
        return false;
    }
    int direction = v->facing;
    unsigned width = ki_fx_le16(raw + 4);
    int height = ki_fx_le16(raw + 6);
    if (v->additive || ki_feedback_region_mode || (direction != 1 && direction != -1) || !width ||
        width > 256 || v->scale_x <= 0 || v->scale_x > 8192 || v->scale_y <= 0 ||
        v->scale_y > 8192) {
        return false;
    }
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2);
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - direction * ox * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    int x0 = xq >> 12, y = yq >> 12;
    int rows = height * v->scale_y >> 12;
    unsigned phase_x = (xq & 4095) ^ (direction < 0 ? 4095 : 0);
    int endpoint = x0 + direction * (int)((phase_x + width * v->scale_x) >> 12);
    int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
    if (x0 <= lo || x0 >= hi - 1 || endpoint <= lo || endpoint >= hi - 1 || rows <= 0 ||
        y >= bottom || (unsigned)y >= 240 || y - rows + 1 < 0) {
        return false;
    }
    if (!ki_scaled_sprite_frame_valid(raw, bytes, width, height, frame)) {
        return false;
    }

    uint16_t display[128], advance[257];
    uint8_t samples[512];
    for (unsigned i = 0; i < 128; ++i) {
        display[i] = ki_fx_rgba(palette[i]);
    }
    unsigned emitted = 0;
    for (unsigned col = 0; col < width; ++col) {
        advance[col] = emitted;
        phase_x += v->scale_x;
        unsigned count = phase_x >> 12;
        phase_x &= 4095;
        while (count--) {
            samples[emitted++] = col;
        }
    }
    advance[width] = emitted;

    int phase_y = ((yq & 4095) ^ 4095) + 4096;
    int limit_y = v->scale_x < 4096 ? 4095 : direction * 2;
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int i = 0; i < rows; ++i, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                phase_y += v->scale_y;
                row = next + 1;
                end = next + *next;
                next = end;
            } while (phase_y <= limit_y);
        }
        uint16_t *line = pixels + y * 320 + x0;
        unsigned col = 0;
        for (const uint8_t *p = row; p < end;) {
            unsigned flags = p[0], count = p[2];
            col += p[1];
            p += 3;
            unsigned first = advance[col], last = advance[col + count];
            if (first != last) {
                int x = x0 + direction * (int)first;
                unsigned leading = (flags >> 1) & 3;
                uint16_t *dest = line + direction * (int)first;
                if (leading) {
                    const unsigned source = p[samples[first] - col] >> 1;
                    if (native_edges) {
                        ki_scaled_sprite_native_edge(dest - direction, display[source], leading);
                    } else {
                        ki_fx_pixel(pixels, x - direction, y, palette[source], leading, 0);
                    }
                }
                if (last - first == count) {
                    /* With scale <=2, equal source/output counts prove every
                     * source column in this run emits exactly one pixel. */
                    unsigned j = 0;
                    for (; j + 1 < count; j += 2) {
                        dest[0] = display[p[j] >> 1];
                        dest[direction] = display[p[j + 1] >> 1];
                        dest += direction * 2;
                    }
                    if (j < count) {
                        *dest = display[p[j] >> 1];
                    }
                } else {
                    unsigned sample = first;
                    for (; sample + 1 < last; sample += 2) {
                        dest[0] = display[p[samples[sample] - col] >> 1];
                        dest[direction] = display[p[samples[sample + 1] - col] >> 1];
                        dest += direction * 2;
                    }
                    if (sample < last) {
                        *dest = display[p[samples[sample] - col] >> 1];
                    }
                }
                unsigned trailing = (flags >> 4) & 3;
                if (trailing) {
                    x = x0 + direction * (int)last;
                    const unsigned source = p[samples[last - 1] - col] >> 1;
                    if (native_edges) {
                        ki_scaled_sprite_native_edge(line + direction * (int)last, display[source],
                                                     trailing);
                    } else {
                        ki_fx_pixel(pixels, x, y, palette[source], trailing, 0);
                    }
                }
            }
            col += count;
            p += count;
        }
    }
    return true;
}

/* Keep the established interior loop separate: clipping must not add branches
 * or register pressure to ordinary on-screen fighter drawing. */
static __attribute__((unused)) bool
ki_draw_scaled_sprite_interior(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                               size_t bytes, const uint16_t *palette, int left, int right,
                               int bottom, KiScaledSpriteFrame *frame) {
    if (ki_draw_scaled_sprite_unclipped_mode(pixels, v, raw, bytes, palette, left, right, bottom,
                                             frame, false)) {
        return true;
    }
    return v->scale_x <= 8192 && v->scale_y <= 8192 &&
           ki_draw_scaled_sprite_clipped(pixels, v, raw, bytes, palette, left, right, bottom,
                                         frame);
}

/* Coliseum's direct fighter renderer uses native RGBA5551. Keep the same
 * original clipping path when the whole-sprite interior guard declines. */
static __attribute__((noinline, unused)) bool
ki_draw_coliseum_scaled_sprite(uint16_t *pixels, const KiHitEffectVisual *v, const uint8_t *raw,
                               size_t bytes, const uint16_t *palette, int left, int right,
                               int bottom, KiScaledSpriteFrame *frame) {
    if (ki_draw_scaled_sprite_unclipped_mode(pixels, v, raw, bytes, palette, left, right, bottom,
                                             frame, true)) {
        return true;
    }
    return v->scale_x <= 8192 && v->scale_y <= 8192 &&
           ki_draw_scaled_sprite_clipped(pixels, v, raw, bytes, palette, left, right, bottom,
                                         frame);
}

bool ki_n64_draw_large_scaled_rgba_sprite(uint16_t *pixels, const KiHitEffectVisual *view,
                                          const uint8_t *raw, size_t bytes, const uint16_t *palette,
                                          KiScaledSpriteFrame *frame);
