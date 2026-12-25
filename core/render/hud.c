/* Draws the HUD declared in hud.h from the HUD sprite data. */

#include "core/render/hud.h"
#include "core/generated/hud_data.h"
#include "core/effects/hit_effects_render.h"
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* Prepared glyph operations preserve original write order and coverage.
 * A full offset also preserves timer7's original isolated bottom-screen pixel. */
typedef struct {
    int32_t offset;
    uint32_t color_coverage;
} GlyphPixel;

typedef struct {
    const GlyphPixel *operations;
    unsigned count;
} Glyph;

static Glyph glyphs[KI_HUD_GLYPHS];
static GlyphPixel *glyph_operations;
static uint16_t bar_colors[2][2][120];
unsigned ki_hud_bytes;

static unsigned le16(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8);
}

static uint16_t rgba(unsigned p) {
    return ((p & 31) << 11) | ((p & 992) << 1) | ((p >> 9) & 62) | 1;
}

/* Channel permutation commutes with the original packed-color blend.
 * 0x739c BGR555 becomes0xe738 RGBA5551;0x7bde becomes0xf7bc. */
static inline uint16_t mix_native(unsigned s, unsigned d, unsigned c) {
    if (c == 1) {
        return ((s & 0xe738) >> 2) + d - ((d & 0xe738) >> 2);
    }
    if (c == 2) {
        return (((s & 0xf7bc) + (d & 0xf7bc)) >> 1) | 1;
    }
    return s - ((s & 0xe738) >> 2) + ((d & 0xe738) >> 2);
}

static unsigned prepare_glyph(const uint8_t *raw, const uint16_t *palette, GlyphPixel *out) {
    int ox = (int16_t)le16(raw), oy = (int16_t)le16(raw + 2), h = le16(raw + 6);
    const uint8_t *p = raw + 8;
    unsigned count = 0;
    for (int row = 0; row < h; ++row) {
        const uint8_t *end = p + *p;
        ++p;
        int x = -ox;
        while (p < end) {
            unsigned flags = p[0], n = p[2];
            x += p[1];
            for (int j = -1; j <= (int)n; ++j) {
                unsigned cov = 0, index;
                if (j < 0) {
                    cov = (flags >> 1) & 3;
                    index = p[3] >> 1;
                    if (!cov) {
                        continue;
                    }
                } else if (j == (int)n) {
                    cov = (flags >> 4) & 3;
                    index = p[n + 2] >> 1;
                    if (!cov) {
                        continue;
                    }
                } else {
                    index = p[j + 3] >> 1;
                }
                int offset = (oy - row) * 320 + x + j;
                if (out) {
                    out[count] = (GlyphPixel){offset, (cov << 16) | palette[index]};
                }
                ++count;
            }
            x += n;
            p += n + 3;
        }
    }
    return count;
}

static unsigned be32(const uint8_t *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

void ki_hud_init(void) {
    int size;
    uint8_t *art = ki_asset_load("/hud.bin", &size);
    assert(art && size == KI_HUD_BYTES);
    uint16_t palette[128];
    ki_assert(!memcmp(art, "KIHU", 4) && be32(art + 4) == KI_HUD_VERSION &&
                  be32(art + 8) == KI_HUD_GLYPHS && be32(art + 12) == KI_HUD_BYTES,
              "Incompatible HUD bank");
    for (unsigned i = 0; i < 128; ++i) {
        palette[i] = rgba((((unsigned)art[16 + i * 2] << 8) | art[16 + i * 2 + 1]) & 32767);
    }
    unsigned count = 0;
    for (unsigned i = 0; i < KI_HUD_GLYPHS; ++i) {
        count += prepare_glyph(art + ki_hud_offsets[i], palette, NULL);
    }
    glyph_operations = malloc(count * sizeof(*glyph_operations));
    assert(glyph_operations);
    unsigned offset = 0;
    for (unsigned i = 0; i < KI_HUD_GLYPHS; ++i) {
        glyphs[i].operations = glyph_operations + offset;
        glyphs[i].count =
            prepare_glyph(art + ki_hud_offsets[i], palette, glyph_operations + offset);
        offset += glyphs[i].count;
    }
    for (unsigned second = 0; second < 2; ++second) {
        for (unsigned row = 0; row < 2; ++row) {
            int base = second ? 0x3f : 0x3df, step = second ? 32 : -1,
                color = row ? base : ((base >> 1) & 0x3def), increment = step,
                toggle = row ? 0 : step;
            for (unsigned x = 0; x < 120; ++x) {
                bar_colors[second][row][x] = rgba(color);
                if ((x & 3) == 3) {
                    color += increment;
                    increment ^= toggle;
                }
            }
        }
    }
    ki_hud_bytes = count * sizeof(*glyph_operations) + sizeof(glyphs) + sizeof(bar_colors);
    free(art);
}

static inline void sprite_limited(uint16_t *pixels, unsigned id, int anchor_x, int anchor_y,
                                  int half, int limit) {
    const Glyph *g = &glyphs[id];
    uint16_t *base = pixels + anchor_y * 320 + anchor_x;
    if (half) {
        for (unsigned i = 0; i < g->count; ++i) {
            uint32_t op = g->operations[i].color_coverage;
            int offset = g->operations[i].offset;
            if ((op & 0x30000) || offset >= limit) {
                continue;
            }
            uint16_t *dst = base + offset;
            *dst = mix_native(op & 65535, *dst, 2);
        }
    } else {
        for (unsigned i = 0; i < g->count; ++i) {
            uint32_t op = g->operations[i].color_coverage;
            int offset = g->operations[i].offset;
            if (offset >= limit) {
                continue;
            }
            uint16_t *dst = base + offset;
            unsigned cov = (op >> 16) & 3;
            *dst = cov ? mix_native(op & 65535, *dst, cov) : (uint16_t)op;
        }
    }
}

static inline void sprite(uint16_t *pixels, unsigned id, int anchor_x, int anchor_y, int half) {
    sprite_limited(pixels, id, anchor_x, anchor_y, half, INT32_MAX);
}

static void bar(uint16_t *pixels, const KiHudPlayer *p, unsigned player, unsigned tick) {
    unsigned count = (p->display_q8 + 128) >> 8;
    if (count > 120) {
        count = 120;
    }
    int dark = p->life_q8 <= 0x2000 && (tick & 4), cap = count || p->life_q8;
    unsigned empty_start = count + (p->flash_tip && cap ? 1 : 0);
    uint16_t gray = rgba((tick & 31) * 0x421);
    uint16_t *row_start = pixels + 4 * 320 + (player ? 176 : 24);
    for (unsigned row = 0; row < 7; ++row, row_start += 320) {
        const uint16_t *colors = bar_colors[p->second_bar != 0][row != 0];
        if (dark) {
            for (unsigned col = 0; col < count; ++col) {
                row_start[col] = ((row_start[col] & 0xe738) >> 2) | 1;
            }
        } else {
            for (unsigned col = 0; col < count; ++col) {
                row_start[col] = mix_native(colors[col], row_start[col], 3);
            }
        }
        uint16_t *edge = row_start + count;
        if (cap) {
            if (!count && p->life_q8 < 128) {
                edge[-1] = rgba(0x4210);
            } else if (!p->danger_tip || !(tick & 4)) {
                edge[-1] = 0xffff;
            }
            if (p->flash_tip) {
                edge[-2] = gray;
                edge[0] = gray;
                if (row == 0) {
                    edge[-321] = gray;
                }
                if (row == 6) {
                    edge[319] = gray;
                }
            }
        }
        if (row) {
            for (unsigned col = empty_start; col < 120; ++col) {
                row_start[col] = ((row_start[col] & 0xf7bc) >> 1) | 1;
            }
        } else {
            for (unsigned col = empty_start; col < 120; ++col) {
                row_start[col] = 1;
            }
        }
    }
}

static void timer_sprite(uint16_t *pixels, unsigned id, int x, int half, bool shifted) {
    /* The original timer 7 contains a stray pixel at row 239. A shifted HUD
     * paints only the top band, so that pixel cannot cross the framebuffer. */
    if (shifted && id == 19) {
        sprite_limited(pixels, id, x, 18, half, (24 - 18) * 320 - x);
    } else {
        sprite(pixels, id, x, 18, half);
    }
}

static void draw_hud(KiSurface *frame, const KiHudState *state, unsigned rows, int timer_half,
                     unsigned hidden_scores) {
    if (rows > KI_HUD_OFFSET_MAX) {
        rows = KI_HUD_OFFSET_MAX;
    }
    uint16_t *p = ki_cpu_address(frame->buffer);
    p += rows * 320;
    ki_cpu_read_begin(p, 320 * 24 * 2);
    unsigned timer = state->timer > 999 ? 999 : state->timer;
    int bottom_pixel = !rows && state->timer_visible &&
                       (timer % 10 == 7 || (timer / 10) % 10 == 7 || timer / 100 == 7);
    if (bottom_pixel) {
        ki_cpu_read_begin(p + 239 * 320, 320 * 2);
    }
    for (unsigned player = 0; player < 2; ++player) {
        if (hidden_scores & (1u << player)) {
            continue;
        }
        unsigned score = ki_hud_display_score(state->players[player].score);
        unsigned divisor = 100000;
        for (unsigned i = 0; i < 6; ++i) {
            sprite(p, (score / divisor) % 10, (player ? 245 : 36) + 8 * i, 20, 0);
            divisor /= 10;
        }
    }
    for (unsigned player = 0; player < 2; ++player) {
        unsigned character = state->players[player].character;
        assert(character < sizeof(ki_hud_character_name) / sizeof(*ki_hud_character_name));
        sprite(p, ki_hud_character_name[character], player ? 208 : 116, 18, 0);
    }
    for (unsigned player = 0; player < 2; ++player) {
        bar(p, &state->players[player], player, state->tick);
    }
    if (state->timer_visible) {
        if (timer >= 100) {
            timer_sprite(p, 12 + timer / 100, 150, timer_half, rows != 0);
            timer_sprite(p, 12 + (timer / 10) % 10, 160, timer_half, rows != 0);
            timer_sprite(p, 12 + timer % 10, 170, timer_half, rows != 0);
        } else {
            timer_sprite(p, 12 + timer / 10, 155, timer_half, rows != 0);
            timer_sprite(p, 12 + timer % 10, 165, timer_half, rows != 0);
        }
    }
    ki_cpu_write_end(p, 320 * 24 * 2);
    if (bottom_pixel) {
        ki_cpu_write_end(p + 239 * 320, 320 * 2);
    }
}

void ki_hud_draw_shifted(KiSurface *frame, const KiHudState *state, unsigned rows) {
    unsigned n = state->timer, fraction = state->timer_fraction;
    int half =
        n > 10 ||
        (n > 0 && (n >= 5 ? fraction < 60 : (fraction < 40 || (fraction >= 50 && fraction < 60))));
    draw_hud(frame, state, rows, half, 0);
}

void ki_hud_draw(KiSurface *frame, const KiHudState *state) {
    ki_hud_draw_shifted(frame, state, 0);
}

void ki_hud_draw_arcade_clock(KiSurface *frame, const KiHudState *state, uint32_t clock,
                              unsigned hidden_scores) {
    /* C204–C260 tests the packed digits and the descending subsecond byte. */
    unsigned digits = clock >> 8, fraction = clock & 0xff;
    bool half = clock && (digits >= 11 || fraction < 60);
    if (digits < 5 && fraction >= 40 && fraction < 50) {
        half = false;
    }
    draw_hud(frame, state, 0, half, hidden_scores);
}

/* Ordinary graphics-enabled result path (8800ba10). Motion is a pure function
 * of the checkpointed queue timer; rendering/skipping frames cannot advance it.
 * Breaker99 shares this path; bonus scores, finisher queues and
 * graphics-disable622c are separate. */
static uint8_t *combo_art;
static uint16_t combo_palette[128], combo_gradient[32];

void ki_hud_combo_init(void) {
    int bytes;
    combo_art = ki_asset_load("/combo.bin", &bytes);
    ki_assert(combo_art && bytes == KI_COMBO_BYTES, "Missing combo bank");
    ki_assert(!memcmp(combo_art, "KICB", 4) && be32(combo_art + 4) == KI_COMBO_VERSION &&
                  be32(combo_art + 8) == KI_COMBO_GLYPHS && be32(combo_art + 12) == KI_COMBO_BYTES,
              "Incompatible combo bank");
    for (unsigned i = 0; i < 128; ++i) {
        combo_palette[i] = (combo_art[16 + i * 2] << 8) | combo_art[17 + i * 2];
    }
    for (unsigned i = 0; i < 32; ++i) {
        combo_gradient[i] = (combo_art[272 + i * 2] << 8) | combo_art[273 + i * 2];
    }
    ki_hud_bytes += bytes + sizeof(combo_palette) + sizeof(combo_gradient);
}

static void combo_sprite(uint16_t *pixels, const KiComboGlyph *glyph, int x, int y_q8, int scale,
                         int additive) {
    KiHitEffectVisual v = {.screen_x_q16 = x * 65536,
                           .screen_y_q16 = y_q8 * 256,
                           .scale_x = scale,
                           .scale_y = scale,
                           .facing = 1,
                           .additive = additive};
    ki_hit_effect_draw_raw(pixels, &v, combo_art + glyph->offset,
                           additive ? combo_gradient : combo_palette);
}

void ki_hud_ready_draw(KiSurface *frame, unsigned remaining) {
    if (!combo_art || !remaining || remaining > 111) {
        return;
    }
    int scale = (111 - (int)remaining) * 160, y = 84 * 256;
    if (scale > 4096) {
        scale = 4096;
    }
    if (remaining < 17) {
        scale = remaining * 256;
        y = remaining * 1344;
    }
    if (!scale) {
        return;
    }
    uint16_t *p = ki_cpu_address(frame->buffer);
    ki_cpu_read_begin(p, 320 * 240 * 2);
    combo_sprite(p, &ki_combo_ready[remaining < 18], 160, y, scale, 0);
    ki_cpu_write_end(p, 320 * 240 * 2);
}

void ki_hud_timeout_draw(KiSurface *frame) {
    if (!combo_art) {
        return;
    }
    uint16_t *p = ki_cpu_address(frame->buffer);
    ki_cpu_read_begin(p, 320 * 240 * 2);
    combo_sprite(p, &ki_combo_rating[16], 160, 64 * 256, 4096, 0);
    ki_cpu_write_end(p, 320 * 240 * 2);
}

void ki_hud_combo_rating_draw(KiSurface *frame, unsigned rating, int x, int y_q8, int scale) {
    if (rating < KI_COMBO_RATING_COUNT) {
        combo_sprite(ki_cpu_address(frame->buffer), &ki_combo_rating[rating], x, y_q8, scale, 0);
    }
}

void ki_hud_combo_draw(KiSurface *frame, const KiAnnouncerState *state, unsigned tick) {
    ki_hud_combo_draw_labels(frame, state, tick, NULL, NULL);
}

void ki_hud_combo_draw_labels(KiSurface *frame, const KiAnnouncerState *state, unsigned tick,
                              KiComboRatingDraw override, void *context) {
    if (!combo_art) {
        return;
    }
    if ((state->timer[0] <= 48 || state->count[0] < 3) &&
        (state->timer[1] <= 48 || state->count[1] < 3)) {
        return;
    }
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    ki_cpu_read_begin(pixels, 320 * 240 * 2);
    for (unsigned side = 0; side < 2; ++side) {
        unsigned timer = state->timer[side], count = state->count[side];
        const bool ultimate = count >= 100;
        const bool breaker = count == 99;
        const unsigned hits = ultimate ? count - 100 : count;
        if (timer <= 48 || timer >= 160 || hits < 3 || hits > 99) {
            continue;
        }
        unsigned age = 160 - timer, n = age < 28 ? age : 28, index = (159 - timer) & 0xfe;
        int y = 1280 * n - 28 * n * (n - 1), scale = ki_combo_flight[index] * 32,
            id = ki_combo_flight[index + 1], x = 80 + 160 * side;
        /* 8800ba28 selects rating 17 for the Ultimate result marker. */
        unsigned rating = ultimate            ? 17
                          : breaker           ? 14
                          : count < 13        ? ki_combo_rating_ids[count - 3]
                          : state->ultra_mode ? 12
                                              : ki_combo_rating_ids[9];
        int rating_scale = id == 16 ? scale : 4096;
        /* 8800bae4..bb0c: breaker contracts by1/8 on counter mask0x4-clear
         * phases, independently of its queue age; it never draws hit digits. */
        if (breaker && !(tick & 4)) {
            rating_scale -= rating_scale >> 3;
        }
        if (timer < 132 &&
            (!override || !override(frame, state, side, x, 58 * 256, rating_scale, context))) {
            combo_sprite(pixels, &ki_combo_rating[rating], x, 58 * 256, rating_scale, 0);
        }
        if (timer < 113 && !breaker) {
            combo_sprite(pixels, &ki_combo_digits[10], x + 12, 72 * 256, 4096, 0);
            if (hits < 10) {
                combo_sprite(pixels, &ki_combo_digits[hits], x - 16, 72 * 256, 4096, 0);
            } else {
                combo_sprite(pixels, &ki_combo_digits[hits / 10], x - 20, 72 * 256, 4096, 0);
                combo_sprite(pixels, &ki_combo_digits[hits % 10], x - 13, 72 * 256, 4096, 0);
            }
        }
        if (id < KI_COMBO_FLYING_COUNT) {
            combo_sprite(pixels, &ki_combo_flying[id], x, y, scale, 1);
        }
    }
    ki_cpu_write_end(pixels, 320 * 240 * 2);
}
