/* Draws selection, versus, and ladder UI using the shared sprite and font bank. */
#include "selection.h"
#define KI_FX_BGR_SURFACE 1
#include "core/effects/hit_effects_render.h"
#include "core/platform_policy.h"
#include <string.h>
#include <assert.h>
#include <stdbool.h>

static unsigned le32(const uint8_t *p) {
    return ki_fx_le16(p) | ki_fx_le16(p + 2) << 16;
}

static unsigned be32(const uint8_t *p) {
    return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3];
}

static const unsigned raw_actor[] = {0, 9, 6, 1, 4, 2, 3, 5, 7, 8, 10};

unsigned ki_selection_name_cue(unsigned character, unsigned side) {
    /* Original40d9a indexed by selection cursor, not native/original fighter ID.
     * Source247d4 adds2000 for the left selection actor (X<160). */
    static const uint16_t cues[] = {1366, 1364, 1368, 1372, 1379, 1521,
                                    1377, 1375, 1370, 1380, 1382};
    return character < 11 && side < 2 ? cues[raw_actor[character]] + (side ? 0 : 2000) : 0;
}

static const uint8_t *source(const KiSelection *s, unsigned address, unsigned bytes) {
    if (address < 0x885a0000 || address - 0x885a0000 > s->bank_size ||
        bytes > s->bank_size - (address - 0x885a0000)) {
        return NULL;
    }
    return s->bank + address - 0x885a0000;
}

static const uint8_t *table(const KiSelection *s, unsigned off) {
    return source(s, le32(s->bank + off), 8);
}

static int backdrop(const KiSelection *s, uint16_t *p, unsigned frame) {
    if (frame >= 5) {
        return 0;
    }
    unsigned address = le32(s->bank + 0xd4 + frame * 4), end = le32(s->bank + 0xd8 + frame * 4);
    if (end <= address || end - address < 4) {
        return 0;
    }
    const uint8_t *r = source(s, address, end - address);
    if (!r || ki_fx_le16(r) != 320 || ki_fx_le16(r + 2) != 240) {
        return 0;
    }
    unsigned at = 4, n = 0;
    while (n < 320 * 240) {
        if (end - address - at < 3) {
            return 0;
        }
        unsigned count = r[at] + 1, color = (unsigned)r[at + 1] << 8 | r[at + 2];
        at += 3;
        if (count > 320 * 240 - n) {
            return 0;
        }
        if (p) {
            for (unsigned i = 0; i < count; ++i) {
                p[n + i] = (uint16_t)color;
            }
        }
        n += count;
    }
    /* Source images have up to three alignment bytes after their final run. */
    return end - address - at < 4;
}

void ki_selection_backdrop_draw(const KiSelection *s, uint16_t *p, unsigned frame) {
    int ok = backdrop(s, p, frame);
    assert(ok);
    (void)ok;
}

static unsigned backdrop_random(KiSelectionBackdrop *b) {
    uint32_t v = (b->rng >> 1) | (b->rng & 0x80000000u);
    v ^= b->rng << 12;
    return b->rng = v ^ (v >> 20);
}

void ki_selection_backdrop_step(KiSelectionBackdrop *b) {
    /* Preserve old phase for the draw, even when this update starts/ends a flash.
     * Source2bf94..2bfb0's two overrides both apply: variant0..2 selects image2. */
    unsigned frame = (unsigned)b->phase >> 2;
    if (!b->phase) {
        if (--b->countdown < 0) {
            b->phase = 1;
            b->countdown = (backdrop_random(b) & 255) + 100;
        }
    } else if (++b->phase >= 20) {
        b->phase = 0;
    }
    if (!(b->countdown & 3)) {
        b->variant = backdrop_random(b) & 63;
    }
    b->frame = b->variant < 3 ? 2 : frame;
}

int ki_selection_init(KiSelection *s, const void *art, size_t art_size, const void *ui,
                      size_t ui_size) {
    memset(s, 0, sizeof(*s));
    const uint8_t *p = ui;
    if (!ki_selection_art_init(&s->art, art, art_size) || !p || ui_size < 18720 ||
        memcmp(p, "KISU", 4) || le32(p + 4) != 1 || le32(p + 8) != ui_size || le32(p + 12) != 32 ||
        le32(p + 16) != 17184 || le32(p + 20) != 18720 || le32(p + 24) != ui_size - 18720 ||
        le32(p + 28)) {
        return 0;
    }
    s->data = p;
    s->palettes = p + 32;
    s->metadata = p + 17184;
    s->bank = p + 18720;
    s->bank_size = le32(p + 24);
    if (s->bank_size < 256) {
        return 0;
    }
    for (unsigned off = 0x38; off <= 0xb0; off += 4) {
        if (!table(s, off)) {
            return 0;
        }
    }
    for (unsigned frame = 0; frame < 5; ++frame) {
        if (!backdrop(s, NULL, frame)) {
            return 0;
        }
    }
    s->characters[0] = s->characters[1] = 11;
    return 1;
}

static inline uint16_t blend_edge(unsigned color, unsigned base, unsigned alpha, bool rgba) {
    if (rgba) {
        return ki_fx_bgr_to_rgba(
            ki_fx_blend(ki_fx_rgba_to_bgr(color), ki_fx_rgba_to_bgr(base), alpha));
    }
    return ki_fx_blend(color, base, alpha);
}

/* Unscaled poses and the VS logo use a palette in the destination format.
 * Only the edge pixels need blending in the arcade's BGR color space. */
static bool draw_group_interior(uint16_t *pixels, const uint8_t *raw, const uint16_t *palette,
                                int x, int y, int facing, unsigned additive, int left, int right,
                                bool rgba) {
    if (ki_feedback_region_mode || left || right != 320 || (rgba && additive)) {
        return false;
    }
    const int width = ki_fx_le16(raw + 4), height = ki_fx_le16(raw + 6);
    x -= facing * (int16_t)ki_fx_le16(raw);
    y += (int16_t)ki_fx_le16(raw + 2);
    const int first = facing > 0 ? x - 1 : x - width;
    const int last = facing > 0 ? x + width : x + 1;
    if (first > 320 || last < -1) {
        return true;
    }
    if (first < 0 || last >= 320) {
        return false;
    }

    const uint8_t *next = raw + 8;
    for (int row = 0; row < height; ++row, --y) {
        const uint8_t *end = next + *next, *p = next + 1;
        next = end;
        if ((unsigned)y >= 240) {
            continue;
        }
        uint16_t *dst = pixels + y * 320 + x;
        while (p < end) {
            if (additive) {
                dst += facing * (*p++);
                while (p < end) {
                    const unsigned code = *p++;
                    if (!code) {
                        break;
                    }
                    const unsigned color = palette[code >> 3];
                    for (unsigned n = (code & 7) + 1; n; --n, dst += facing) {
                        const unsigned base = *dst, sum = color + base;
                        const unsigned carry = (color ^ base ^ sum) & 0x8420;
                        *dst = (uint16_t)(sum | (carry - (carry >> 5)));
                    }
                }
            } else {
                const unsigned flags = p[0], count = p[2];
                dst += facing * p[1];
                p += 3;
                if (!count) {
                    continue;
                }
                const unsigned leading = (flags >> 1) & 3, trailing = (flags >> 4) & 3;
                if (leading) {
                    dst[-facing] = blend_edge(palette[*p >> 1], dst[-facing], leading, rgba);
                }
                for (unsigned i = 0; i < count; ++i, dst += facing) {
                    *dst = palette[*p++ >> 1];
                }
                if (trailing) {
                    *dst = blend_edge(palette[p[-1] >> 1], *dst, trailing, rgba);
                }
            }
        }
    }
    return true;
}

static void group(uint16_t *p, const uint8_t *g, unsigned frame, const uint16_t *palette, int x,
                  int y, int facing, unsigned additive, int left, int right) {
    unsigned n = ki_fx_le16(g + 2);
    if (!n) {
        return;
    }
    assert(frame < n);
    unsigned offset = le32(g + 8 + frame * 4);
    assert(offset < le32(g + 4));
    if (KI_FAST_SELECTION &&
        draw_group_interior(p, g + offset, palette, x, y, facing, additive, left, right, false)) {
        return;
    }
    KiHitEffectVisual v = {.screen_x_q16 = x * 65536,
                           .screen_y_q16 = y * 65536,
                           .scale_x = 4096,
                           .scale_y = 4096,
                           .facing = facing,
                           .additive = additive};
    ki_hit_effect_draw_bounds_raw(p, &v, g + offset, palette, left, right);
}

void ki_selection_body(KiSelection *s, uint16_t *p, unsigned actor, unsigned frame,
                       unsigned variant, int x, int y, int facing, int left, int right) {
    if (actor >= 11 || frame >= 20 || variant >= 8) {
        return;
    }
    unsigned palette = s->metadata[188 + actor * 16 + variant * 2],
             gradient = s->metadata[189 + actor * 16 + variant * 2];
    uint16_t colors[128];
    for (unsigned i = 0; i < 128; ++i) {
        colors[i] = ki_fx_le16(s->palettes + palette * 256 + i * 2);
    }
    group(p, table(s, 0x5c + actor * 8), frame, colors, x, y, facing, 0, left, right);
    const uint8_t *glow = table(s, 0x60 + actor * 8);
    if (ki_fx_le16(glow + 2)) {
        for (unsigned i = 0; i < 32; ++i) {
            colors[i] = ki_fx_le16(s->metadata + 540 + gradient * 64 + i * 2);
        }
        group(p, glow, frame, colors, x, y, facing, 1, left, right);
    }
}

void ki_selection_widget(KiSelection *s, uint16_t *p, unsigned pair, unsigned frame, int x, int y) {
    ki_selection_widget_scale(s, p, pair, frame, x, y, 4096);
}

static void selection_widget_scale(KiSelection *s, uint16_t *p, unsigned pair, unsigned frame,
                                   int x, int y, unsigned scale, int rgba) {
    if (pair != 0x38 && pair != 0x40 && pair != 0x48 && pair != 0x50) {
        return;
    }
    /* Source1905c strips low3 palette flag bits before loading128colors. VS
     * palette has flag4; using the unmasked pointer shifts every color by2. */
    const uint8_t *pal = source(s, le32(s->bank + pair) & ~7u, 256), *g = table(s, pair + 4);
    if (frame >= ki_fx_le16(g + 2) || le32(g + 8 + frame * 4) == le32(g + 4)) {
        return;
    }
    unsigned offset = le32(g + 8 + frame * 4);
    assert(offset < le32(g + 4));
    /* Convert the VS logo palette once per picture. The general scaler
     * converts each opaque pixel, leaving too little time for both movies. */
    if (KI_FAST_SELECTION && rgba && scale == 4096) {
        uint16_t display[128];
        for (unsigned i = 0; i < 128; ++i) {
            display[i] = ki_fx_bgr_to_rgba(ki_fx_le16(pal + i * 2));
        }
        if (draw_group_interior(p, g + offset, display, x, y, 1, 0, 0, 320, true)) {
            return;
        }
    }
    uint16_t colors[128];
    for (unsigned i = 0; i < 128; ++i) {
        colors[i] = ki_fx_le16(pal + i * 2);
    }
    KiHitEffectVisual v = {.screen_x_q16 = x * 65536,
                           .screen_y_q16 = y * 65536,
                           .scale_x = (int)scale,
                           .scale_y = (int)scale,
                           .facing = 1};
    ki_hit_effect_draw_rect_format(p, &v, g + offset, colors, 0, 320, 240, rgba);
}

void ki_selection_widget_scale(KiSelection *s, uint16_t *p, unsigned pair, unsigned frame, int x,
                               int y, unsigned scale) {
    selection_widget_scale(s, p, pair, frame, x, y, scale, 0);
}

static void font_pixel(uint16_t *p, int x, int y, unsigned coverage, unsigned shadow, unsigned ink,
                       unsigned rows, int rgba) {
    if (!coverage || (unsigned)x >= 317 || (unsigned)y >= rows) {
        return;
    }
    uint16_t *d = p + y * 320 + x;
    unsigned old = y < 238 ? d[643] : 0;
    if (rgba) {
        old = ki_fx_rgba_to_bgr(old);
    }
    unsigned shade = coverage == 8 ? (shadow ? 0 : ((old & 0x7bde) >> 1))
                                   : old - ((old & (shadow ? 0x7bde : 0x739c)) >> (shadow ? 1 : 2));
    if (y < 238) {
        d[643] = rgba ? ki_fx_bgr_to_rgba(shade) : shade;
    }
    if (coverage == 8) {
        *d = rgba ? ki_fx_bgr_to_rgba(ink) : ink;
        return;
    }
    unsigned color = old;
    const unsigned masks[] = {0x6318, 0x739c, 0x7bde};
    for (unsigned bit = 0; bit < 3; ++bit) {
        if (coverage & (1u << bit)) {
            color -= ((old & masks[bit]) >> (3 - bit)), color += ((ink & masks[bit]) >> (3 - bit));
        }
    }
    *d = (uint16_t)(rgba ? ki_fx_bgr_to_rgba(color) : color);
}

static int glyph_id(const KiSelection *s, unsigned c) {
    return c >= 32 && c < 92 ? (int8_t)s->metadata[120 + c - 32] : -1;
}

enum { FONT_ZOOM_ONE = 256 };

/* A zero-length run marks the end of a glyph row. */
static int font_run(const uint8_t **data, unsigned *value) {
    const uint8_t *r = *data;
    const int code = (int8_t)*r++;
    if (code != -1) {
        *value = code < 0 ? *r++ : (unsigned)code;
    }
    *data = r;
    return code == -1 ? 0 : code < 0 ? -code : 1;
}

static void font_scaled_row(uint16_t *p, int x, int y, uint32_t *coverage, int width, unsigned rows,
                            unsigned fade, int rgba) {
    enum { COVERAGE_DIVISOR = 8 * FONT_ZOOM_ONE * FONT_ZOOM_ONE };

    for (int col = 0; col < width; ++col) {
        const unsigned opacity =
            (coverage[col] * (8 - fade) + COVERAGE_DIVISOR / 2) / COVERAGE_DIVISOR;
        font_pixel(p, x + col, y, opacity, 0, 0x7fff, rows, rgba);
        coverage[col] = 0;
    }
}

/* Area-filter the source runs. A downscaled source row can touch at most two output rows. */
static void font_scaled_glyph(uint16_t *p, const uint8_t *r, int x_q8, int y_q8, int zoom,
                              unsigned rows, unsigned fade, int rgba) {
    enum { MAX_WIDTH = 40 };

    const int w = ki_fx_le16(r), h = ki_fx_le16(r + 2);
    const int x = x_q8 >> 8, y = y_q8 >> 8;
    const int x_frac = x_q8 & 255, y_frac = y_q8 & 255;
    const int width = (x_frac + w * zoom + 255) >> 8;
    if (width > MAX_WIDTH) {
        return;
    }

    uint32_t coverage[2][MAX_WIDTH] = {0};
    r += 4;
    for (int row = 0; row < h; ++row) {
        const int top = y_frac + row * zoom;
        const int out_y = top >> 8;
        const int room = FONT_ZOOM_ONE - (top & 255);
        const int first_height = zoom < room ? zoom : room;
        const int next_height = zoom - first_height;
        uint32_t *first = coverage[out_y & 1], *next = coverage[(out_y + 1) & 1];

        unsigned value;
        int col = 0, count;
        while ((count = font_run(&r, &value))) {
            if (value && col < w) {
                const int end = col + count < w ? col + count : w;
                int left = x_frac + col * zoom;
                const int right = x_frac + end * zoom;
                for (int sx = left >> 8; left < right; ++sx) {
                    const int boundary = (sx + 1) * FONT_ZOOM_ONE;
                    const int span_end = boundary < right ? boundary : right;
                    const unsigned weight = value * (span_end - left);
                    first[sx] += weight * first_height;
                    next[sx] += weight * next_height;
                    left = span_end;
                }
            }
            col += count;
        }
        if (zoom >= room) {
            font_scaled_row(p, x, y + out_y, first, width, rows, fade, rgba);
        }
    }
    const int bottom = y_frac + h * zoom;
    if (bottom & 255) {
        const int out_y = bottom >> 8;
        font_scaled_row(p, x, y + out_y, coverage[out_y & 1], width, rows, fade, rgba);
    }
}

static void selection_text(KiSelection *s, uint16_t *p, const char *text, int x, int y,
                           unsigned font, unsigned shadow, unsigned centered, unsigned ink,
                           unsigned rows, unsigned fade, int rgba, int zoom) {
    if (font > 3) {
        return;
    }
    unsigned scale = ki_fx_le16(s->metadata + 180 + font * 2);
    int width = 0;
    for (const char *c = text; *c; ++c) {
        int id = glyph_id(s, (unsigned char)*c);
        width += ((id >= 0 ? s->metadata[id] : 20) * scale) >> 12;
    }
    const int scaled_x = x * FONT_ZOOM_ONE - (centered ? width * zoom / 2 : 0);
    x -= centered ? width / 2 : 0;
    const uint8_t *root = table(s, 0xb4 + font * 4);
    int offset = 0;
    for (const char *c = text; *c; ++c) {
        int id = glyph_id(s, (unsigned char)*c);
        if (id >= 0 && id < 50) {
            /* Source227b8: apostrophe reuses comma eleven pixels higher; punctuation
             *42+ uses the separate source font table atc4. Advance keeps original id. */
            int glyph = id == 41 ? 36 : id,
                dy = (int8_t)s->metadata[60 + glyph] - (id == 41 ? 11 : 0);
            const uint8_t *atlas = glyph >= 42 ? table(s, 0xc4) : root;
            unsigned index = glyph >= 42 ? (unsigned)glyph - 42 : (unsigned)glyph;
            if (!atlas) {
                return;
            }
            const uint8_t *r = atlas + be32(atlas + 12 + index * 4);
            if (zoom < FONT_ZOOM_ONE) {
                font_scaled_glyph(p, r, scaled_x + offset * zoom, y * FONT_ZOOM_ONE + dy * zoom,
                                  zoom, rows, fade, rgba);
            } else {
                const int w = ki_fx_le16(r), h = ki_fx_le16(r + 2);
                r += 4;
                for (int row = 0; row < h; ++row) {
                    unsigned value;
                    int col = 0, count;
                    while ((count = font_run(&r, &value))) {
                        if (col < w && value > fade) {
                            const int end = col + count < w ? col + count : w;
                            for (int i = col; i < end; ++i) {
                                font_pixel(p, x + offset + i, y + dy + row, value - fade, shadow,
                                           ink, rows, rgba);
                            }
                        }
                        col += count;
                    }
                }
            }
        }
        offset += ((id >= 0 ? s->metadata[id] : 20) * scale) >> 12;
    }
}

void ki_selection_text(KiSelection *s, uint16_t *p, const char *text, int x, int y, unsigned font,
                       unsigned shadow) {
    selection_text(s, p, text, x, y, font, shadow, 1, 0x7fff, 238, 0, 0, FONT_ZOOM_ONE);
}

void ki_selection_text_scaled(KiSelection *s, uint16_t *p, const char *text, int x, int y,
                              unsigned font, int zoom, unsigned fade, int rgba) {
    if (zoom > 0 && zoom <= FONT_ZOOM_ONE && fade < 8) {
        selection_text(s, p, text, x, y, font, 0, 1, 0x7fff, 238, fade, rgba, zoom);
    }
}

void ki_selection_text_left(KiSelection *s, uint16_t *p, const char *text, int x, int y,
                            unsigned font, unsigned shadow) {
    selection_text(s, p, text, x, y, font, shadow, 0, 0x7fff, 238, 0, 0, FONT_ZOOM_ONE);
}

void ki_selection_text_left_ink(KiSelection *s, uint16_t *p, const char *text, int x, int y,
                                unsigned font, unsigned shadow, uint16_t ink) {
    selection_text(s, p, text, x, y, font, shadow, 0, ink, 238, 0, 0, FONT_ZOOM_ONE);
}

void ki_selection_text_left_ink_rgba(KiSelection *s, uint16_t *p, const char *text, int x, int y,
                                     unsigned font, unsigned shadow, uint16_t ink) {
    selection_text(s, p, text, x, y, font, shadow, 0, ink, 238, 0, 1, FONT_ZOOM_ONE);
}

void ki_selection_text_left_rgba(KiSelection *s, uint16_t *p, const char *text, int x, int y,
                                 unsigned font, unsigned shadow) {
    selection_text(s, p, text, x, y, font, shadow, 0, 0x7fff, 238, 0, 1, FONT_ZOOM_ONE);
}

void ki_selection_text_color_rgba(KiSelection *s, uint16_t *p, const char *t, int x, int y,
                                  unsigned font, uint16_t ink) {
    selection_text(s, p, t, x, y, font, 0, 1, ink, 239, 0, 1, FONT_ZOOM_ONE);
}

static void selection_step(KiSelection *s, const unsigned characters[2],
                           const KiSelectionSpin *spin) {
    unsigned count = 11; /* Eyedol follows Fulgore in every carousel. */
    int period = (int)count * 46;
    for (unsigned p = 0; p < 2; ++p) {
        unsigned ch = characters[p] < 11 ? characters[p] : 0, raw = raw_actor[ch];
        int goal = ((raw + count - 3) % count) * 46;
        if (s->characters[p] == 11) {
            s->carousel[p] = goal;
        }
        if (s->characters[p] != ch) {
            s->animation[p] = 0;
        } else if (!spin || !s->confirmed[p] || s->animation[p] != 10) {
            s->animation[p] = (s->animation[p] + 1) % 80;
        }
        s->characters[p] = ch;
        if (spin && spin[p].duration) {
            s->carousel[p] = (goal + spin[p].offset + period) % period;
            continue;
        }
        int delta = (goal - s->carousel[p] + period * 3 / 2) % period - period / 2;
        s->carousel[p] = (s->carousel[p] +
                          (delta > 4    ? 4
                           : delta < -4 ? -4
                                        : delta) +
                          period) %
                         period;
    }
}

void ki_selection_step(KiSelection *s, const KiSession *session) {
    selection_step(s, session->characters, session->spin);
}

size_t ki_selection_flash_offset(const KiSelection *s) {
    const uint8_t *first = source(s, le32(s->bank + 0xd8), 1);
    const uint8_t *end = source(s, le32(s->bank + 0xe8), 0);
    return first && end == s->bank + s->bank_size ? (size_t)(first - s->data) : 0;
}

void ki_selection_ladder_step(KiSelection *s, const unsigned characters[2]) {
    selection_step(s, characters, NULL);
}

void ki_selection_feedback(KiSelection *s, const unsigned variants[2],
                           const unsigned confirmed[2]) {
    for (unsigned p = 0; p < 2; ++p) {
        s->variants[p] = variants[p] % 6;
        s->confirmed[p] = confirmed[p];
        s->confirm_ticks[p] = confirmed[p] ? s->confirm_ticks[p] + 1 : 0;
    }
}

void ki_selection_palette(const KiSelection *s, unsigned native_character, unsigned variant,
                          uint16_t colors[128], uint16_t gradient[32]) {
    assert(native_character < 11 && variant < 6);
    unsigned raw = raw_actor[native_character];
    unsigned palette = s->metadata[188 + raw * 16 + variant * 2],
             glow = s->metadata[189 + raw * 16 + variant * 2];
    for (unsigned i = 0; i < 128; ++i) {
        colors[i] = ki_fx_le16(s->palettes + palette * 256 + i * 2);
    }
    for (unsigned i = 0; i < 32; ++i) {
        gradient[i] = ki_fx_le16(s->metadata + 540 + glow * 64 + i * 2);
    }
}

unsigned ki_selection_palette_id(const KiSelection *s, unsigned native_character,
                                 unsigned variant) {
    assert(native_character < 11 && variant < 6);
    return s->metadata[188 + raw_actor[native_character] * 16 + variant * 2];
}

void ki_selection_row(KiSelection *s, uint16_t *p, int offset, int y) {
    static const unsigned portrait[] = {2, 4, 5, 6, 7, 8, 9, 10, 3, 1, 11};
    unsigned count = 11; /* Eyedol follows Fulgore in every carousel. */
    for (int pass = 0; pass < 2; ++pass) {
        for (unsigned i = 0; i < count; ++i) {
            int x = -offset + (int)(i + pass * count) * 46;
            ki_selection_art_portrait(&s->art, p, portrait[i], x >= 119 && x < 158, x, y);
        }
    }
}

void ki_selection_ladder_column(KiSelection *s, uint16_t *p, const unsigned opponents[11],
                                unsigned bout, int scroll) {
    /* Source2a6b8..2a7f0,2a848..2aa20: shadow existing pixels at(+4,+4),
     * then source250f4 portrait. Past opponents blend; upcoming ones are opaque. */
    static const unsigned portrait[] = {2, 1, 9, 4, 7, 5, 6, 8, 10, 3, 11};
    assert(bout < 11);
    for (unsigned i = 0; i < 11; ++i) {
        assert(opponents[i] < 11);
        int y = 90 + (int)bout * 56 + scroll - (int)i * 56, shadow = y + 4;
        int top = shadow < 0 ? 0 : shadow, bottom = shadow + 46 > 240 ? 240 : shadow + 46;
        if (KI_FAST_SELECTION && !((uintptr_t)p & 3)) {
            typedef uint32_t ShadowWord __attribute__((may_alias));
            for (int row = top; row < bottom; ++row) {
                ShadowWord *words = (ShadowWord *)(p + row * 320 + 140);
                for (unsigned w = 0; w < 22; ++w) {
                    words[w] = (words[w] & 0x7bde7bdeu) >> 1;
                }
            }
        } else {
            for (int row = top; row < bottom; ++row) {
                for (int x = 140; x < 184; ++x) {
                    uint16_t *d = p + row * 320 + x;
                    *d = (*d & 0x7bde) >> 1;
                }
            }
        }
        ki_selection_art_portrait(&s->art, p, portrait[opponents[i]], i >= bout, 136, y);
    }
}

void ki_selection_ladder_side_overlay(KiSelection *s, uint16_t *p, const unsigned opponents[11],
                                      unsigned bout, int scroll, unsigned human_side) {
    ki_selection_ladder_column(s, p, opponents, bout, scroll);
    for (unsigned slot = 0; slot < 2; ++slot) {
        unsigned side = slot ^ human_side, raw = raw_actor[s->characters[slot]];
        /* Original2419c moves the CPU body outward by the remaining scroll. Body
         * phase/confirmation and name timing retain the native selection policy. */
        int x = side ? 240 : 80;
        if (slot == 1) {
            x += side ? scroll : -scroll;
        }
        ki_selection_body(s, p, raw, s->animation[slot] / 4, s->variants[slot], x, 176,
                          side ? -1 : 1, 0, 320);
        if (x >= 60 && x < 261) {
            ki_selection_text(s, p, (const char *)s->metadata + 364 + raw * 16, x, 164, 2, 0);
        }
    }
}

void ki_selection_ladder_overlay(KiSelection *s, uint16_t *p, const unsigned opponents[11],
                                 unsigned bout, int scroll) {
    ki_selection_ladder_side_overlay(s, p, opponents, bout, scroll, 0);
}

void ki_selection_ladder_draw_frame(KiSelection *s, uint16_t *p, const unsigned opponents[11],
                                    unsigned bout, int scroll, unsigned background_frame) {
    ki_selection_backdrop_draw(s, p, background_frame);
    ki_selection_ladder_overlay(s, p, opponents, bout, scroll);
}

void ki_selection_ladder_draw(KiSelection *s, uint16_t *p, const unsigned opponents[11],
                              unsigned bout, int scroll) {
    ki_selection_ladder_draw_frame(s, p, opponents, bout, scroll, 0);
}

static void versus_overlay(KiSelection *s, uint16_t *p, unsigned movie_tick, unsigned human_side,
                           int rgba) {
    unsigned frame = 2 * (movie_tick / 2 + 1);
    if (frame > 41) {
        frame = 41;
    }
    selection_widget_scale(s, p, 0x48, frame, 160, 208, 4096, rgba);
    for (unsigned side = 0; side < 2; ++side) {
        unsigned raw = raw_actor[s->characters[side ^ human_side]];
        selection_text(s, p, (const char *)s->metadata + 364 + raw * 16, side ? 240 : 80, 164, 2, 0,
                       1, 0x7fff, 238, 0, rgba, FONT_ZOOM_ONE);
    }
}

void ki_selection_versus_overlay(KiSelection *s, uint16_t *p, unsigned movie_tick,
                                 unsigned human_side) {
    versus_overlay(s, p, movie_tick, human_side, 0);
}

void ki_selection_versus_overlay_rgba(KiSelection *s, uint16_t *p, unsigned movie_tick,
                                      unsigned human_side) {
    versus_overlay(s, p, movie_tick, human_side, 1);
}

void ki_selection_side_overlay(KiSelection *s, uint16_t *p, unsigned player_count,
                               unsigned human_side) {
    /* Original2b1dc..2b238: background, fighters/names, then portrait rows/badges. */
    for (unsigned slot = 0; slot < player_count; ++slot) {
        unsigned side = slot ^ human_side;
        unsigned raw = raw_actor[s->characters[slot]];
        ki_selection_body(s, p, raw, s->animation[slot] / 4, s->variants[slot], side ? 240 : 80,
                          176, side ? -1 : 1, 0, 320);
        ki_selection_text(s, p, (const char *)s->metadata + 364 + raw * 16, side ? 240 : 80, 164, 2,
                          0);
    }
    for (unsigned slot = 0; slot < player_count; ++slot) {
        unsigned side = slot ^ human_side;
        int y = side ? 191 : 4;
        if (s->confirmed[slot]) {
            y = side ? 191 + 2 * (int)s->confirm_ticks[slot] : 6 - 2 * (int)s->confirm_ticks[slot];
        }
        ki_selection_row(s, p, s->carousel[slot], y);
        if (!s->confirmed[slot]) {
            ki_selection_widget(s, p, 0x38, side, 139, y + 2);
        }
    }
}

void ki_selection_welcome(KiSelection *s, uint16_t *p, const unsigned ticks[2]) {
    for (unsigned side = 0; side < 2; ++side) {
        if (ticks[side]) {
            ki_selection_text(s, p, "WELCOME", side ? 240 : 80, 120, 1, 0);
        }
    }
}

void ki_selection_draw_overlay(KiSelection *s, uint16_t *p) {
    ki_selection_side_overlay(s, p, 2, 0);
}

void ki_selection_draw_frame(KiSelection *s, uint16_t *p, unsigned background_frame,
                             unsigned player_count) {
    assert(player_count == 1 || player_count == 2);
    ki_selection_backdrop_draw(s, p, background_frame);
    ki_selection_side_overlay(s, p, player_count, 0);
}

void ki_selection_draw(KiSelection *s, uint16_t *p) {
    ki_selection_draw_frame(s, p, 0, 2);
}

void ki_selection_text_color(KiSelection *s, uint16_t *p, const char *t, int x, int y,
                             unsigned font, uint16_t ink) {
    selection_text(s, p, t, x, y, font, 0, 1, ink, 239, 0, 0, FONT_ZOOM_ONE);
}

void ki_selection_grid_glyph(KiSelection *s, uint16_t *p, unsigned glyph, int x, int y) {
    if (glyph >= 42) {
        return;
    }
    const uint8_t *atlas = table(s, 0xb4 + (glyph == 36 || glyph == 37 ? 0 : 4));
    const uint8_t *r = atlas + be32(atlas + 12 + glyph * 4);
    int w = ki_fx_le16(r), h = ki_fx_le16(r + 2), row = 0, col = 0;
    r += 4;
    while (row < h) {
        int code = (int8_t)*r++;
        if (code == -1) {
            ++row;
            col = 0;
            continue;
        }
        unsigned count = 1, value = code;
        if (code < 0) {
            count = -code;
            value = *r++;
        }
        for (unsigned i = 0; i < count; ++i, ++col) {
            if (col < w) {
                font_pixel(p, x + col, y + row, value, 0, 0x7fff, 238, 0);
            }
        }
    }
}

void ki_selection_qualify(KiSelection *s, uint16_t *p, unsigned frame, const uint16_t palette[128],
                          int x, int y) {
    const uint8_t *g = table(s, 0x58);
    assert(frame < ki_fx_le16(g + 2));
    group(p, g, frame, palette, x, y, 1, 0, 0, 320);
}

static void selection_text_source(KiSelection *s, uint16_t *p, const char *label, int x, int y,
                                  unsigned font, uint16_t ink, unsigned fade, int rgba) {
    unsigned scale = ki_fx_le16(s->metadata + 180 + font * 2);
    for (const unsigned char *c = (const unsigned char *)label; *c; ++c) {
        if (*c == 9) {
            x = ((x + 3) & ~31) + 28;
            continue;
        }
        char glyph[2] = {(char)*c, 0};
        selection_text(s, p, glyph, x, y, font, 0, 0, ink, 239, fade, rgba, FONT_ZOOM_ONE);
        int id = glyph_id(s, *c);
        x += ((id >= 0 ? s->metadata[id] : 20) * scale) >> 12;
    }
}

void ki_selection_text_source(KiSelection *s, uint16_t *p, const char *label, int x, int y,
                              unsigned font, uint16_t ink, unsigned fade) {
    selection_text_source(s, p, label, x, y, font, ink, fade, 0);
}

void ki_selection_text_source_rgba(KiSelection *s, uint16_t *p, const char *label, int x, int y,
                                   unsigned font, uint16_t ink, unsigned fade) {
    selection_text_source(s, p, label, x, y, font, ink, fade, 1);
}
