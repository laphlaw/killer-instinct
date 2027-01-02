#include "core/render/hud.h"
#include "core/generated/hud_data.h"
#include "core/effects/hit_effects_render.h"
#include "platform/n64/src/io/assets.h"
#include <assert.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

/* Keep one word per pixel. The timer 7 has an isolated pixel on row 239,
 * so offsets must cover more than the HUD band. All glyphs share 128 colors. */
typedef struct {
    signed offset : 22;
    unsigned paired : 1;
    unsigned coverage : 2;
    unsigned index : 7;
} GlyphPixel;

_Static_assert(sizeof(GlyphPixel) == 4, "HUD pixel plan must fit in one word");
static uint16_t glyph_palette[128];

typedef struct {
    const GlyphPixel *operations;
    unsigned count;
} Glyph;

static Glyph glyphs[KI_HUD_GLYPHS];
#include "arcade_join_prompt.h"
static Glyph press_start_glyph;
static unsigned cpu_score_display, cpu_score_side;

void ki_n64_hud_set_cpu_score(unsigned display, unsigned side) {
    cpu_score_display = display;
    cpu_score_side = side;
}

static GlyphPixel *glyph_operations;
static _Alignas(8) uint16_t bar_colors[2][2][120];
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

static unsigned prepare_glyph(const uint8_t *raw, GlyphPixel *out) {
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
                    out[count] = (GlyphPixel){.offset = offset, .coverage = cov, .index = index};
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

static void glyph_pack(GlyphPixel *ops, unsigned count);

static void init_hud_glyphs(const uint8_t *art, int size) {
    assert(art && size == KI_HUD_BYTES);
    ki_assert(!memcmp(art, "KIHU", 4) && be32(art + 4) == KI_HUD_VERSION &&
                  be32(art + 8) == KI_HUD_GLYPHS && be32(art + 12) == KI_HUD_BYTES,
              "Incompatible HUD bank");
    for (unsigned i = 0; i < 128; ++i) {
        glyph_palette[i] = rgba((((unsigned)art[16 + i * 2] << 8) | art[16 + i * 2 + 1]) & 32767);
    }
    unsigned count = 0;
    for (unsigned i = 0; i < KI_HUD_GLYPHS; ++i) {
        count += prepare_glyph(art + ki_hud_offsets[i], NULL);
    }
    count += prepare_glyph(ki_hud_press_start, NULL);
    glyph_operations = malloc(count * sizeof(*glyph_operations));
    assert(glyph_operations);
    unsigned offset = 0;
    for (unsigned i = 0; i < KI_HUD_GLYPHS; ++i) {
        glyphs[i].operations = glyph_operations + offset;
        glyphs[i].count = prepare_glyph(art + ki_hud_offsets[i], glyph_operations + offset);
        glyph_pack(glyph_operations + offset, glyphs[i].count);
        offset += glyphs[i].count;
    }
    press_start_glyph.operations = glyph_operations + offset;
    press_start_glyph.count = prepare_glyph(ki_hud_press_start, glyph_operations + offset);
    glyph_pack(glyph_operations + offset, press_start_glyph.count);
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
    ki_hud_bytes = count * sizeof(*glyph_operations) + sizeof(glyphs) + sizeof(bar_colors) +
                   sizeof(glyph_palette);
}

void ki_hud_init(void) {
    int size = 0;
    uint8_t *art = ki_asset_load("/hud.bin", &size);
    init_hud_glyphs(art, size);
    free(art);
}

void ki_n64_hud_init(void *workspace, unsigned capacity) {
    int size = 0;
    const bool loaded = ki_n64_asset_load_into("/hud.bin", workspace, capacity, &size);
    ki_assert(loaded, "Missing HUD bank");
    init_hud_glyphs(workspace, size);
}

// Store pairs of consecutive opaque pixels in adjacent original plan entries.
// The scalar limit and half-coverage paths still decode each plan entry.
static void glyph_pack(GlyphPixel *ops, unsigned count) {
    for (unsigned i = 0; i + 1 < count; ++i) {
        if (ops[i].coverage || ops[i + 1].coverage || ops[i + 1].offset != ops[i].offset + 1) {
            continue;
        }
        ops[i].paired = true;
        ++i;
    }
}

static inline void sprite_packed(uint16_t *base, const Glyph *glyph) {
    const GlyphPixel *ops = glyph->operations, *end = ops + glyph->count;
    while (ops < end) {
        const int offset = ops->offset;
        const uint32_t color = glyph_palette[ops->index];
        if (ops->paired) {
            const uint32_t next = glyph_palette[ops[1].index];
            uint16_t *dst = base + offset;
            if ((uintptr_t)dst & 2) {
                dst[0] = (uint16_t)color;
                dst[1] = next;
            } else {
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
                const uint32_t packed = (color << 16) | next;
#else
                const uint32_t packed = (next << 16) | color;
#endif
                memcpy(dst, &packed, sizeof packed);
            }
            ops += 2;
        } else {
            uint16_t *dst = base + offset;
            const unsigned coverage = ops->coverage;
            *dst = coverage ? mix_native(color, *dst, coverage) : (uint16_t)color;
            ++ops;
        }
    }
}

static inline void sprite_limited(uint16_t *pixels, unsigned id, int anchor_x, int anchor_y,
                                  int half, int limit) {
    const Glyph *g = &glyphs[id];
    uint16_t *base = pixels + anchor_y * 320 + anchor_x;
    if (ki_n64_flat_hud_active && !half && limit == INT32_MAX) {
        sprite_packed(base, g);
        return;
    }
    if (half) {
        for (unsigned i = 0; i < g->count; ++i) {
            GlyphPixel op = g->operations[i];
            int offset = op.offset;
            if (op.coverage || offset >= limit) {
                continue;
            }
            uint16_t *dst = base + offset;
            *dst = mix_native(glyph_palette[op.index], *dst, 2);
        }
    } else {
        for (unsigned i = 0; i < g->count; ++i) {
            GlyphPixel op = g->operations[i];
            int offset = op.offset;
            if (offset >= limit) {
                continue;
            }
            uint16_t *dst = base + offset;
            uint16_t color = glyph_palette[op.index];
            *dst = op.coverage ? mix_native(color, *dst, op.coverage) : color;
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

typedef uint64_t HudWord __attribute__((may_alias));

static void bar_packed(uint16_t *pixels, const KiHudPlayer *p, unsigned player, unsigned tick) {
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

        unsigned col = 0;
        if (dark) {
            for (; col + 4 <= count; col += 4) {
                HudWord *dst = (HudWord *)(row_start + col);
                *dst = ((*dst & UINT64_C(0xe738e738e738e738)) >> 2) | UINT64_C(0x0001000100010001);
            }
            for (; col < count; ++col) {
                row_start[col] = ((row_start[col] & 0xe738) >> 2) | 1;
            }
        } else {
            for (; col + 4 <= count; col += 4) {
                HudWord *dst = (HudWord *)(row_start + col);
                HudWord src = *(const HudWord *)(colors + col);
                *dst = src - ((src & UINT64_C(0xe738e738e738e738)) >> 2) +
                       ((*dst & UINT64_C(0xe738e738e738e738)) >> 2);
            }
            for (; col < count; ++col) {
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

        col = empty_start;
        if (row) {
            for (; col < 120 && (col & 3); ++col) {
                row_start[col] = ((row_start[col] & 0xf7bc) >> 1) | 1;
            }
            for (; col < 120; col += 4) {
                HudWord *dst = (HudWord *)(row_start + col);
                *dst = ((*dst & UINT64_C(0xf7bcf7bcf7bcf7bc)) >> 1) | UINT64_C(0x0001000100010001);
            }
        } else {
            for (; col < 120 && (col & 3); ++col) {
                row_start[col] = 1;
            }
            for (; col < 120; col += 4) {
                *(HudWord *)(row_start + col) = UINT64_C(0x0001000100010001);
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

void ki_hud_draw_shifted(KiSurface *frame, const KiHudState *state, unsigned rows) {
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
        if (cpu_score_display != KI_N64_HUD_CPU_SCORE && player == cpu_score_side) {
            if (cpu_score_display == KI_N64_HUD_CPU_PRESS_START) {
                sprite_packed(p + 20 * 320 + (player ? 271 : 62), &press_start_glyph);
            }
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
        if (ki_n64_flat_hud_active && ((uintptr_t)p & 7) == 0) {
            bar_packed(p, &state->players[player], player, state->tick);
        } else {
            bar(p, &state->players[player], player, state->tick);
        }
    }
    if (state->timer_visible) {
        unsigned n = state->timer;
        if (n > 999) {
            n = 999;
        }
        int half =
            n > 10 ||
            (n > 0 && (n >= 5 ? (state->timer_fraction < 60)
                              : (state->timer_fraction < 40 ||
                                 (state->timer_fraction >= 50 && state->timer_fraction < 60))));
        if (n >= 100) {
            timer_sprite(p, 12 + n / 100, 150, half, rows != 0);
            timer_sprite(p, 12 + (n / 10) % 10, 160, half, rows != 0);
            timer_sprite(p, 12 + n % 10, 170, half, rows != 0);
        } else {
            timer_sprite(p, 12 + n / 10, 155, half, rows != 0);
            timer_sprite(p, 12 + n % 10, 165, half, rows != 0);
        }
    }
    ki_cpu_write_end(p, 320 * 24 * 2);
    if (bottom_pixel) {
        ki_cpu_write_end(p + 239 * 320, 320 * 2);
    }
}

void ki_hud_draw(KiSurface *frame, const KiHudState *state) {
    ki_hud_draw_shifted(frame, state, 0);
}

/* Ordinary graphics-enabled result path (8800ba10). Motion is a pure function
 * of the checkpointed queue timer; rendering/skipping frames cannot advance it.
 * Breaker99 shares this path; bonus scores, finisher queues and
 * graphics-disable622c are separate. */
static uint8_t *combo_art;

const uint8_t *ki_n64_hud_combo_bank(void) {
    return combo_art;
}

static bool combo_flight_spans_enabled, combo_flight_art_matches;

static void check_combo_flight_art(const uint8_t *data, unsigned bytes) {
    uint32_t hash = UINT32_C(2166136261);
    for (unsigned i = 0; i < bytes; ++i) {
        hash = (hash ^ data[i]) * UINT32_C(16777619);
    }
    combo_flight_art_matches = hash == KI_REACTOR_COMBO_BANK_HASH;
}

static uint16_t combo_palette[128], combo_gradient[32];
#include "hud_breaker_pulse.h"

void ki_n64_hud_combo_init(void *workspace, unsigned capacity) {
    int bytes;
    const bool loaded = ki_n64_asset_load_into("/combo.bin", workspace, capacity, &bytes);
    ki_assert(loaded && bytes == KI_COMBO_BYTES, "Missing combo bank");
    /* Keep only the decoded glyphs on the heap. The asset's in-place decode
     * also needs temporary bytes, already covered by the boot workspace. */
    combo_art = malloc(KI_COMBO_BYTES);
    ki_assert(combo_art, "Could not retain combo bank");
    memcpy(combo_art, workspace, KI_COMBO_BYTES);
    ki_assert(!memcmp(combo_art, "KICB", 4) && be32(combo_art + 4) == KI_COMBO_VERSION &&
                  be32(combo_art + 8) == KI_COMBO_GLYPHS && be32(combo_art + 12) == KI_COMBO_BYTES,
              "Incompatible combo bank");
    for (unsigned i = 0; i < 128; ++i) {
        combo_palette[i] = (combo_art[16 + i * 2] << 8) | combo_art[17 + i * 2];
    }
    for (unsigned i = 0; i < 32; ++i) {
        combo_gradient[i] = (combo_art[272 + i * 2] << 8) | combo_art[273 + i * 2];
    }
    check_combo_flight_art(combo_art, bytes);
    for (unsigned i = 0; i < 128; ++i) {
        settled_rgba_palette[i] = ki_fx_rgba(combo_palette[i]);
    }
    const KiComboGlyph *breaker = &ki_combo_rating[14];
    breaker_pulse_ready = combo_flight_art_matches &&
                          breaker_prepare_shrink(combo_art + breaker->offset, breaker->bytes);
    ki_hud_bytes += bytes + sizeof(combo_palette) + sizeof(combo_gradient) +
                    sizeof(settled_rgba_palette) + sizeof(breaker_pulse_rows);
}

static bool settled_hud_glyph(const KiComboGlyph *glyph) {
    const uintptr_t address = (uintptr_t)glyph;
    return (address >= (uintptr_t)ki_combo_rating &&
            address < (uintptr_t)(ki_combo_rating + KI_COMBO_RATING_COUNT)) ||
           (address >= (uintptr_t)ki_combo_digits &&
            address < (uintptr_t)(ki_combo_digits + KI_COMBO_DIGITS_COUNT));
}

static void combo_sprite(uint16_t *pixels, const KiComboGlyph *glyph, int x, int y_q8, int scale,
                         int additive) {
    KiHitEffectVisual v = {.screen_x_q16 = x * 65536,
                           .screen_y_q16 = y_q8 * 256,
                           .scale_x = scale,
                           .scale_y = scale,
                           .facing = 1,
                           .additive = additive};
    const uint8_t *raw = combo_art + glyph->offset;
    const uintptr_t flying_base = (uintptr_t)ki_combo_flying;
    const uintptr_t glyph_address = (uintptr_t)glyph;
    if (combo_flight_spans_enabled && combo_flight_art_matches && ki_cpu_hud_fast_applied &&
        !ki_feedback_region_mode && additive && v.facing == 1 && scale > 0 &&
        glyph_address >= flying_base && glyph_address < flying_base + sizeof ki_combo_flying) {
        const unsigned id = (glyph_address - flying_base) / sizeof *glyph;
        if (!combo_flight_draw_rsp(pixels, id, &v, combo_gradient)) {
            combo_flight_draw_spans(pixels, id, &v, combo_gradient);
        }
        return;
    }
    if (!additive && ki_n64_flat_hud_active && glyph == &ki_combo_rating[14] &&
        breaker_pulse_ready && scale == KI_BREAKER_PULSE_SCALE) {
        KiHitEffectVisual unity = v;
        unity.scale_x = unity.scale_y = 4096;
        if (settled_label_draw(pixels, &unity, breaker_pulse_rows, combo_palette)) {
            return;
        }
    }
    if (!additive &&
        ((ki_n64_flat_hud_active && settled_hud_glyph(glyph)) || glyph == &ki_combo_ready[0] ||
         glyph == &ki_combo_ready[1]) &&
        settled_label_draw(pixels, &v, raw, combo_palette)) {
        return;
    }
    ki_hit_effect_draw_raw(pixels, &v, raw, additive ? combo_gradient : combo_palette);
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
