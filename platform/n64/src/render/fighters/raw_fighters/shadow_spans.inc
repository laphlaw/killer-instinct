/* Shadow and scaled-sprite span painters. Private section of raw_fighters.c. */

/* Whole-sprite admission has checked both edge samples of every run.
 * Unit scale and near-unit enlargement draw each source sample at least once. */
static inline __attribute__((always_inline)) void
shadow_blend_interior(uint16_t *dst, unsigned color, unsigned alpha) {
    if (surface_bgr) {
        *dst = ki_fx_blend(color, *dst, alpha);
        return;
    }
    unsigned prior = *dst;
    if (alpha == 1) {
        color = ((color & 0xe738) >> 2) + prior - ((prior & 0xe738) >> 2);
    } else if (alpha == 2) {
        color = ((color & 0xf7bc) + (prior & 0xf7bc)) >> 1;
    } else {
        color = color - ((color & 0xe738) >> 2) + ((prior & 0xe738) >> 2);
    }
    *dst = color | 1;
}

static inline void shadow_display_palette(uint16_t *colors, const uint16_t *palette) {
    if (surface_bgr) {
        memcpy(colors, palette, 128 * sizeof(*colors));
        return;
    }
    /* Each operation stays in its own 16-bit pixel, in native memory order. */
    for (unsigned i = 0; i < 128; i += 4) {
        uint64_t word;
        memcpy(&word, palette + i, sizeof word);
        word = ((word & UINT64_C(0x001f001f001f001f)) << 11) |
               ((word & UINT64_C(0x03e003e003e003e0)) << 1) |
               ((word & UINT64_C(0x7c007c007c007c00)) >> 9) | UINT64_C(0x0001000100010001);
        memcpy(colors + i, &word, sizeof word);
    }
}

static inline __attribute__((always_inline)) void
draw_shadow_interior(uint16_t *pixels, const uint8_t *raw, const uint16_t *display_colors,
                     const uint16_t *repeat_column, const uint16_t *advance, int x0, int y,
                     int rows, int phase_y, int scale_y, int d, unsigned source_width) {
    const uint8_t *next = raw + 8, *row = next, *end = next;
    for (int output = 0; output < rows; ++output, --y) {
        phase_y -= 4096;
        if (phase_y <= 4095) {
            do {
                row = next + 1;
                end = next + *next;
                next = end;
                phase_y += scale_y;
            } while (phase_y <= d * 2);
        }
        uint16_t *line = pixels + y * 320 + x0;
        unsigned column = 0;
        for (const uint8_t *p = row; p < end;) {
            unsigned flags = p[0], skip = p[1], count = p[2];
            p += 3;
            column += skip;
            assert(column + count <= source_width);
            if (!count) {
                continue;
            }
            uint16_t *dst = line + d * (int)(advance ? advance[column] : column);
            unsigned leading = (flags >> 1) & 3;
            if (leading) {
                shadow_blend_interior(dst - d, display_colors[p[0] >> 1], leading);
            }
            unsigned j = 0;
            while (j < count) {
                unsigned stop = repeat_column ? repeat_column[column + j] - column : count;
                if (stop > count) {
                    stop = count;
                }
                while (j + 4 <= stop) {
                    /* The cartridge uses bit zero of a body pixel for arena camera data. */
                    dst[0] = display_colors[p[j] >> 1];
                    dst[d] = display_colors[p[j + 1] >> 1];
                    dst[d * 2] = display_colors[p[j + 2] >> 1];
                    dst[d * 3] = display_colors[p[j + 3] >> 1];
                    j += 4;
                    dst += 4 * d;
                }
                while (j < stop) {
                    *dst = display_colors[p[j++] >> 1];
                    dst += d;
                }
                if (j < count) {
                    dst[0] = dst[d] = display_colors[p[j++] >> 1];
                    dst += 2 * d;
                }
            }
            unsigned trailing = (flags >> 4) & 3;
            if (trailing) {
                shadow_blend_interior(dst, display_colors[p[count - 1] >> 1], trailing);
            }
            column += count;
            p += count;
        }
    }
}

/* One sprite's inputs to the span painters, fixed for every row. */
typedef struct {
    uint16_t *pixels;
    const KiHitEffectVisual *v;
    const uint8_t *raw;
    const uint16_t *palette, *display_colors, *repeat_column, *advance;
    const uint8_t *sample_map;
    unsigned map_count, source_width;
    int left, right, bottom, d, x0, phase_x, rows;
    bool repeat_ready;
} ShadowSprite;

/* The position in a row, and the edge state of its current run. */
typedef struct {
    int x, phase;
    unsigned last;
    int emitted, clipped_start, clipped_end;
} ShadowRun;

/* Keep the raw painter for clips, including its linear row-wrap edges. */
static inline __attribute__((always_inline)) void draw_shadow_unscaled(const ShadowSprite *s, int y,
                                                                       int phase_y) {
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint8_t *raw = s->raw;
    const uint16_t *palette = s->palette;
    const unsigned source_width = s->source_width;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    const int x0 = s->x0;
    const int rows = s->rows, bottom = s->bottom;
    int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
    int endpoint = x0 + d * (int)source_width;
    if ((d == 1 || d == -1) && !v->additive && !ki_feedback_region_mode && rows > 0 && y < bottom &&
        (unsigned)y < 240 && y - rows + 1 >= 0 && x0 > lo && x0 < hi - 1 && endpoint > lo &&
        endpoint < hi - 1) {
        uint16_t display_colors[128];
        shadow_display_palette(display_colors, palette);
        if (d > 0) {
            draw_shadow_interior(pixels, raw, display_colors, NULL, NULL, x0, y, rows,
                                 phase_y + 4096, v->scale_y, 1, source_width);
        } else {
            draw_shadow_interior(pixels, raw, display_colors, NULL, NULL, x0, y, rows,
                                 phase_y + 4096, v->scale_y, -1, source_width);
        }
    } else {
        ki_hit_effect_draw_rect_raw(pixels, v, raw, palette, left, right, bottom);
    }
}

/* Near 1x enlargement repeats a few source columns; other scales map each
 * output sample to its source column. */
static inline __attribute__((always_inline)) void build_shadow_columns(ShadowSprite *s,
                                                                       uint16_t repeat_column[256],
                                                                       uint16_t advance[256],
                                                                       uint8_t sample_map[512]) {
    const KiHitEffectVisual *v = s->v;
    const int d = s->d, phase_x = s->phase_x;
    const unsigned source_width = s->source_width;
    unsigned map_count = 0;
    const bool repeat_ready =
        (d == 1 || d == -1) && source_width <= 256 && v->scale_x > 4096 && v->scale_x <= 4608;
    if (repeat_ready) {
        /* Walk backwards from the phase just past the sprite. A wrap in
         * the fractional advance is precisely a second emitted copy. */
        unsigned step = v->scale_x - 4096;
        unsigned phase = phase_x + source_width * v->scale_x;
        unsigned next = source_width;
        for (unsigned column = source_width; column--;) {
            if ((phase & 4095) < step) {
                next = column;
            }
            repeat_column[column] = next;
            phase -= v->scale_x;
            advance[column] = phase >> 12;
        }
    }
    if (!repeat_ready && (d == 1 || d == -1) && source_width <= 256 && v->scale_x > 0 &&
        v->scale_x <= 8192) {
        unsigned phase = phase_x;
        for (unsigned column = 0; column < source_width; ++column) {
            phase += v->scale_x;
            unsigned count = phase >> 12;
            phase &= 4095;
            while (count--) {
                sample_map[map_count++] = column;
            }
        }
    }
    s->repeat_ready = repeat_ready;
    s->map_count = map_count;
}

static inline __attribute__((always_inline)) bool draw_shadow_repeat_interior(const ShadowSprite *s,
                                                                              int y, int phase_y) {
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint8_t *raw = s->raw;
    const uint16_t *display_colors = s->display_colors;
    const uint16_t *repeat_column = s->repeat_column;
    const unsigned source_width = s->source_width;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    const int x0 = s->x0;
    const bool repeat_ready = s->repeat_ready;
    const uint16_t *advance = s->advance;
    const int phase_x = s->phase_x, rows = s->rows, bottom = s->bottom;
    if (repeat_ready && !v->additive && !ki_feedback_region_mode && rows > 0 && v->scale_y > 0 &&
        y < bottom && (unsigned)y < 240 && y - rows + 1 >= 0) {
        int endpoint = x0 + d * ((phase_x + (int)source_width * v->scale_x) >> 12);
        int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
        if (x0 > lo && x0 < hi - 1 && endpoint > lo && endpoint < hi - 1) {
            if (d > 0) {
                draw_shadow_interior(pixels, raw, display_colors, repeat_column, advance, x0, y,
                                     rows, phase_y + 4096, v->scale_y, 1, source_width);
            } else {
                draw_shadow_interior(pixels, raw, display_colors, repeat_column, advance, x0, y,
                                     rows, phase_y + 4096, v->scale_y, -1, source_width);
            }
            return true;
        }
    }
    return false;
}

/* Additive runs: a skip, then color and length codes until a zero code. */
static inline __attribute__((always_inline)) const uint8_t *
draw_shadow_additive(const ShadowSprite *s, ShadowRun *r, const uint8_t *p, const uint8_t *end,
                     int y) {
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint16_t *palette = s->palette;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    unsigned skip = *p++;
    r->phase += skip * v->scale_x;
    r->x += d * (r->phase >> 12);
    r->phase &= 4095;
    while (p < end) {
        unsigned code = *p++;
        if (!code) {
            break;
        }
        unsigned c = palette[code >> 3];
        r->phase += ((code & 7) + 1) * v->scale_x;
        unsigned n = r->phase >> 12;
        r->phase &= 4095;
        if (d != 1 && d != -1) {
            while (n--) {
                ki_fx_bounded_pixel(pixels, r->x, y, c, 4, 1, left, right);
                r->x += d;
            }
            continue;
        }
        /* Keep the complete span advance, including every offscreen pixel. Only
         * its intersection with both clip rectangles can modify the canvas.
         * Wide intermediates avoid introducing overflow in clipping arithmetic. */
        int lo = left > 0 ? left : 0, hi = right < 320 ? right : 320;
        int64_t first = 0, last = n, start = r->x;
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
            ki_fx_pixel(pixels, (int)(start + d * j), y, c, 4, 1);
        }
        r->x = (int)(start + (int64_t)d * n);
    }
    return p;
}

static inline __attribute__((always_inline)) void
draw_shadow_repeat_run(const ShadowSprite *s, ShadowRun *r, const uint8_t *p, unsigned flags,
                       unsigned n, unsigned span_column, int endpoint, int y) {
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint16_t *palette = s->palette;
    const uint16_t *display_colors = s->display_colors;
    const uint16_t *repeat_column = s->repeat_column;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    /* Near 1x enlargement emits one copy of every source pixel.
     * The original phase inserts just a few repeats across each row. */
    if ((flags >> 1) & 3) {
        ki_fx_bounded_pixel(pixels, r->x - d, y, palette[p[0] >> 1], (flags >> 1) & 3, 0, left,
                            right);
    }
    uint16_t *destination = pixels + y * 320 + r->x;
    unsigned j = 0;
    while (j < n) {
        unsigned stop = repeat_column[span_column + j] - span_column;
        if (stop > n) {
            stop = n;
        }
        if (d > 0) {
            while (j + 4 <= stop) {
                destination[0] = display_colors[p[j] >> 1];
                destination[1] = display_colors[p[j + 1] >> 1];
                destination[2] = display_colors[p[j + 2] >> 1];
                destination[3] = display_colors[p[j + 3] >> 1];
                j += 4;
                destination += 4;
            }
            while (j < stop) {
                *destination++ = display_colors[p[j++] >> 1];
            }
        } else {
            while (j + 4 <= stop) {
                destination[0] = display_colors[p[j] >> 1];
                destination[-1] = display_colors[p[j + 1] >> 1];
                destination[-2] = display_colors[p[j + 2] >> 1];
                destination[-3] = display_colors[p[j + 3] >> 1];
                j += 4;
                destination -= 4;
            }
            while (j < stop) {
                *destination-- = display_colors[p[j++] >> 1];
            }
        }
        if (j < n) {
            uint16_t color = display_colors[p[j++] >> 1];
            destination[0] = destination[d] = color;
            destination += 2 * d;
        }
    }
    assert(destination == pixels + y * 320 + endpoint);
    r->emitted = 1;
    r->last = palette[p[n - 1] >> 1];
    r->phase = (r->phase + n * v->scale_x) & 4095;
    r->x = endpoint;
}

/* Other unclipped scales take their samples from the row's column map. */
static inline __attribute__((always_inline)) void
draw_shadow_mapped_run(const ShadowSprite *s, ShadowRun *r, const uint8_t *p, unsigned flags,
                       unsigned n, unsigned span_column, int endpoint, int y) {
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint16_t *palette = s->palette;
    const uint16_t *display_colors = s->display_colors;
    const uint8_t *sample_map = s->sample_map;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    const int x0 = s->x0;
    unsigned first = d * (r->x - x0), end_sample = d * (endpoint - x0);
    assert(first <= end_sample);
    if (first < end_sample) {
        /* The map was built from this row's original initial DDA phase.
         * Monotone samples between its endpoints belong to this run. */
        unsigned first_source = sample_map[first];
        unsigned last_source = sample_map[end_sample - 1];
        assert(first_source >= span_column && last_source < span_column + n);
        if ((flags >> 1) & 3) {
            unsigned lead = palette[p[first_source - span_column] >> 1];
            ki_fx_bounded_pixel(pixels, r->x - d, y, lead, (flags >> 1) & 3, 0, left, right);
        }
        const uint8_t *map = sample_map + first;
        unsigned count = end_sample - first;
        uint16_t *destination = pixels + y * 320 + r->x;
        if (d > 0) {
            for (unsigned j = 0; j < count; ++j) {
                destination[j] = display_colors[p[map[j] - span_column] >> 1];
            }
        } else {
            for (unsigned j = 0; j < count; ++j) {
                destination[-(int)j] = display_colors[p[map[j] - span_column] >> 1];
            }
        }
        r->emitted = 1;
        r->last = palette[p[last_source - span_column] >> 1];
    }
    r->phase = (r->phase + n * v->scale_x) & 4095;
    r->x = endpoint;
}

static inline __attribute__((always_inline)) void
draw_shadow_scaled_run(const ShadowSprite *s, ShadowRun *r, const uint8_t *p, unsigned flags,
                       unsigned n, int endpoint, int y) {
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint16_t *palette = s->palette;
    const uint16_t *display_colors = s->display_colors;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    /* Both edge samples and all emitted pixels lie in this row. The
     * original DDA still decides which source pixels emit and how often. */
    uint16_t *destination = pixels + y * 320 + r->x;
    for (unsigned j = 0; j < n; ++j) {
        r->phase += v->scale_x;
        unsigned count = r->phase >> 12;
        r->phase &= 4095;
        if (!count) {
            continue;
        }
        r->last = palette[p[j] >> 1];
        if (!r->emitted && ((flags >> 1) & 3)) {
            ki_fx_bounded_pixel(pixels, r->x - d, y, r->last, (flags >> 1) & 3, 0, left, right);
        }
        r->emitted = 1;
        uint16_t color = display_colors[p[j] >> 1];
        while (count--) {
            *destination = color;
            destination += d;
        }
    }
    r->x = endpoint;
}

/* Runs that cross a clip edge, and every other scale. */
static inline __attribute__((always_inline)) void
draw_shadow_clipped_run(const ShadowSprite *s, ShadowRun *r, const uint8_t *p, unsigned flags,
                        unsigned n, int y, int clipped_run) {
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint16_t *palette = s->palette;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    for (unsigned j = 0; j < n; ++j) {
        unsigned c = palette[p[j] >> 1];
        r->phase += v->scale_x;
        unsigned count = r->phase >> 12;
        r->phase &= 4095;
        if (!count) {
            continue;
        }
        /* Shrink12200/12318 shifts flags only when its first emitted pixel is
         * inside the near boundary. An entirely skipped prefix retains flags
         * for the trailing blend, just like the enlarge clipped-run branch. */
        if (!r->emitted && v->scale_x < 4096) {
            r->clipped_start = d < 0 ? r->x >= right : r->x < left;
        }
        if (!r->emitted && !r->clipped_start && ((flags >> 1) & 3)) {
            int edge_x = r->x - d, edge_y = y;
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
                ki_fx_pixel(pixels, edge_x, edge_y, c, (flags >> 1) & 3, 0);
            } else {
                ki_fx_bounded_pixel(pixels, edge_x, edge_y, c, (flags >> 1) & 3, 0, left, right);
            }
        }
        r->emitted = 1;
        r->last = c;
        /* An enlarged source pixel can repeat hundreds of times before it
         * reaches the viewport. Keep the leading blend and fractional phase
         * above, then advance the invisible prefix in one step. */
        if (v->scale_x > 4096 && clipped_run && left < right) {
            int gap = d == 1 ? left - r->x : d == -1 ? r->x - right + 1 : 0;
            if (gap > 0) {
                unsigned skip = (unsigned)gap < count ? (unsigned)gap : count;
                r->x += d * (int)skip;
                count -= skip;
            }
        }
        while (count--) {
            /* Unscaled mirrored clipping (11310/112a0) starts at the row-end
             * address itself. Its first opaque pixel can therefore land at x320,
             * which is column0 of the next row in the linear framebuffer. */
            if (!KI_PRESENTATION_ROW_CLIP && v->scale_x == 4096 && d < 0 && r->x == 320 &&
                left == 0 && right == 320) {
                ki_fx_pixel(pixels, 0, y + 1, c, 4, 0);
            } else {
                ki_fx_bounded_pixel(pixels, r->x, y, c, 4, 0, left, right);
            }
            r->x += d;
            /* Shrink12238/12350 ends the row immediately after the far edge:
             * otherwise a later outside run can blend back onto column319. */
            if (clipped_run &&
                (d < 0 ? (v->scale_x < 4096 ? r->x < left : r->x == left) : r->x == right)) {
                r->clipped_end = 1;
                break;
            }
        }
        if (r->clipped_end) {
            break;
        }
    }
}

/* One opaque run. Returns false when the row ends. */
static inline __attribute__((always_inline)) bool draw_shadow_run(const ShadowSprite *s,
                                                                  ShadowRun *r, const uint8_t **pp,
                                                                  unsigned *source_column, int y) {
    const uint8_t *p = *pp;
    uint16_t *pixels = s->pixels;
    const KiHitEffectVisual *v = s->v;
    const uint8_t *raw = s->raw;
    const unsigned map_count = s->map_count, source_width = s->source_width;
    const bool repeat_ready = s->repeat_ready;
    const int left = s->left;
    const int right = s->right;
    const int d = s->d;
    const int x0 = s->x0;
    unsigned flags = p[0], skip = p[1], n = p[2];
    p += 3;
    r->phase += skip * v->scale_x;
    r->x += d * (r->phase >> 12);
    r->phase &= 4095;
    r->last = 0;
    r->emitted = 0;
    unsigned span_column = *source_column + skip;
    *source_column = span_column + n;
    /* Enlarge clipping 11e58/11f80 bypasses the flags>>2 instruction when
     * the run begins outside the near edge. Its trailing blend therefore
     * retains the original flags, including this visible arcade quirk. */
    /* Unscaled clipped runs (112d4–11348) also end before the far
     * boundary blend; an x-only mask incorrectly colors the cut edge. */
    int width = ki_fx_le16(raw + 4) * v->scale_x >> 12;
    int clip_runs =
        v->scale_x != 4096 || (left || right != KI_FX_LINEAR_WRAP_RIGHT) ||
        (d > 0 ? (x0 < left || x0 + width > right) : (x0 >= right || x0 - width < left));
    r->clipped_start = clip_runs && (d < 0 ? r->x >= right : r->x <= left);
    r->clipped_end = 0;
    int endpoint = r->x + d * ((r->phase + n * v->scale_x) >> 12);
    /* 1103c–11088/11308: an unscaled run ending exactly at the near
     * clip boundary is wholly skipped, including its trailing edge. */
    if (v->scale_x == 4096 && clip_runs && (d > 0 ? endpoint <= left : endpoint >= right)) {
        r->x = endpoint;
        p += n;
        *pp = p;
        return true;
    }
    int clipped_run =
        clip_runs && (r->clipped_start || (d < 0 ? endpoint < left : endpoint >= right));
    if (clip_runs && (d < 0 ? (v->scale_x < 4096 ? r->x < left : r->x <= left) : r->x >= right)) {
        return false;
    }
    if (repeat_ready && !clipped_run && !r->clipped_start && n && (unsigned)y < 240 &&
        ki_feedback_region_row(y) && r->x > 0 && r->x < 319 && endpoint > 0 && endpoint < 319 &&
        span_column + n <= source_width) {
        draw_shadow_repeat_run(s, r, p, flags, n, span_column, endpoint, y);
    } else if (map_count && !clipped_run && !r->clipped_start && n && (unsigned)y < 240 &&
               ki_feedback_region_row(y) && r->x > 0 && r->x < 319 && endpoint > 0 &&
               endpoint < 319 && d * (r->x - x0) >= 0 &&
               (unsigned)(d * (endpoint - x0)) <= map_count) {
        draw_shadow_mapped_run(s, r, p, flags, n, span_column, endpoint, y);
    } else if (v->scale_x > 0 && v->scale_x != 4096 && (d == 1 || d == -1) && !clipped_run && n &&
               (unsigned)y < 240 && ki_feedback_region_row(y) && r->x > 0 && r->x < 319 &&
               endpoint > 0 && endpoint < 319) {
        draw_shadow_scaled_run(s, r, p, flags, n, endpoint, y);
    } else {
        draw_shadow_clipped_run(s, r, p, flags, n, y, clipped_run);
    }
    if (r->clipped_end) {
        return false; /* 11eb8/11fe0 ends the row before trailing blend. */
    }
    unsigned trailing = (flags >> (r->clipped_start && v->scale_x != 4096 ? 2 : 4)) & 3;
    if (r->emitted && trailing) {
        ki_fx_bounded_pixel(pixels, r->x, y, r->last, trailing, 0, left, right);
    }
    *pp = p + n;
    return true;
}

static inline void draw_shadow_spans(uint16_t *pixels, const KiHitEffectVisual *v,
                                     const uint8_t *raw, const uint16_t *palette, int left,
                                     int right, int bottom) {
    int ox = (int16_t)ki_fx_le16(raw), oy = (int16_t)ki_fx_le16(raw + 2),
        height = ki_fx_le16(raw + 6), d = v->facing;
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - d * ox * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + oy * v->scale_y;
    int y = yq >> 12, x0 = xq >> 12, phase_x = (xq & 4095) ^ (d < 0 ? 4095 : 0);
    unsigned source_width = ki_fx_le16(raw + 4);
    int rows = height * v->scale_y >> 12, phase_y = (yq & 4095) ^ 4095;
    ShadowSprite s = {.pixels = pixels,
                      .v = v,
                      .raw = raw,
                      .palette = palette,
                      .left = left,
                      .right = right,
                      .bottom = bottom,
                      .d = d,
                      .x0 = x0,
                      .phase_x = phase_x,
                      .rows = rows,
                      .source_width = source_width};
    if (v->scale_x == 4096) {
        draw_shadow_unscaled(&s, y, phase_y);
        return;
    }
    uint16_t display_colors[128];
    shadow_display_palette(display_colors, palette);
    uint16_t repeat_column[256], advance[256];
    uint8_t sample_map[512];
    s.display_colors = display_colors;
    s.repeat_column = repeat_column;
    s.advance = advance;
    s.sample_map = sample_map;
    build_shadow_columns(&s, repeat_column, advance, sample_map);
    if (draw_shadow_repeat_interior(&s, y, phase_y)) {
        return;
    }
    const uint8_t *next = raw + 8, *row = next, *end = next;
    phase_y += 4096;
    for (int output = 0; output < rows && y >= -1; ++output, --y) {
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
        /* Keep the two offscreen rows whose edge can wrap into the display. */
        if (y > 240 || (bottom < 240 && y >= bottom) || !ki_feedback_region_dispatch(y)) {
            continue;
        }
        /* Additive pixels never use the ordinary body's adjacent-row edge writes.
         * Advance the original source/DDA above, then omit wholly invisible rows. */
        if (v->additive && (unsigned)y >= 240) {
            continue;
        }
        ShadowRun r = {.x = x0, .phase = phase_x};
        unsigned source_column = 0;
        const uint8_t *p = row;
        while (p < end) {
            if (v->additive) {
                p = draw_shadow_additive(&s, &r, p, end, y);
            } else if (!draw_shadow_run(&s, &r, &p, &source_column, y)) {
                break;
            }
        }
    }
}
