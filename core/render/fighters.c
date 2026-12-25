/* Loads and decodes fighter sprites, caches them, and draws fighters with
 * their shadows, glow and palette effects. */

#include "core/render/fighters.h"
#include "core/render/fighter_frame_bounds.h"
#include "core/fighter_body.h"
#include "core/render_effect_policy.h"
#include "core/generated/fighter_stream_data.h"
#include "core/simulation/animation.h"
#ifndef KI_SURFACE_BGR
#define KI_SURFACE_BGR(s) 0
#endif
#ifndef KI_SURFACE_HAS_FIGHTER_GROUND
#define KI_SURFACE_HAS_FIGHTER_GROUND(s) 0
#define KI_SURFACE_FIGHTER_GROUND(s, p, f, r, n, c) ((void)(c), 0)
#define KI_SURFACE_FIGHTER_GROUND_REVERSE(s) 0
#endif
static unsigned surface_bgr;
static unsigned body_bottom = 240;
static const uint8_t *source_palettes;
static unsigned source_palette_count;

void ki_fighters_source_palettes(const uint8_t *data, unsigned count) {
    source_palettes = data;
    source_palette_count = data ? count : 0;
}

#define KI_FX_BGR_SURFACE surface_bgr
#define KI_SHADOW_BGR_SURFACE surface_bgr
#include "core/effects/shadow_draw.h"
#include "core/effects/glow_draw.h"
#include "core/effects/hit_effects_render.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Cartridge keeps every original compressed group. Three LRU slots per player
 * retain idle/walk/current action, and only the current frame is expanded. */
#define GROUP_SLOTS 3
#ifndef KI_FIGHTER_EFFECT_CACHE_SLOTS
#define KI_FIGHTER_EFFECT_CACHE_SLOTS 0
#endif
unsigned ki_fighters_load_us, ki_fighters_bytes, ki_fighters_prepare_us, ki_fighters_run_bytes;
unsigned ki_fighters_last_transfer_us, ki_fighters_last_decode_us, ki_fighters_last_transfer_bytes;
unsigned ki_fighters_cache_misses, ki_fighters_transfer_total_bytes, ki_fighters_max_transfer_us;
static int stream_handle;
#if KI_FIGHTER_EFFECT_CACHE_SLOTS == 0
static uint8_t *effects;
#else
static int effect_stream_handle;
static unsigned effect_group_capacity;
#endif
static uint16_t palette_bgr[KI_FIGHTER_ASSET_CHARACTERS][128],
    palette_rgba[KI_FIGHTER_ASSET_CHARACTERS][128], effect_palettes[14][32];
static uint16_t player_colors[2][128], player_gradients[2][32];
static bool player_palette_active[2];
static KiAnimationState animation[2];
static unsigned visual_glow_override[2];
static unsigned visual_group[2], visual_frame[2], visual_glow[2], visual_character[2], serial;
static unsigned visual_cinematic[2], visual_clip[2], visual_palette[2];
static const KiFinishingState *visual_finishing;
static uint8_t visual_render_flags[2];
static uint8_t visual_glow_phase[2];

typedef struct {
    const KiFighterGroup *group;
    uint8_t *data;
    unsigned stamp;
} GroupSlot;

static GroupSlot slots[2][GROUP_SLOTS];
#if KI_FIGHTER_EFFECT_CACHE_SLOTS > 0
static GroupSlot effect_slots[KI_FIGHTER_EFFECT_CACHE_SLOTS];
#endif
typedef KiFighterBodyRun SpriteRun;

typedef struct {
    const uint8_t *raw;
    uint32_t group_offset, frame_offset, shadow_bytes;
    int origin_x, origin_y, width, height;
    unsigned run_count, color_count;
    SpriteRun runs[KI_BODY_RUN_CAPACITY];
    uint16_t colors[KI_BODY_COLOR_CAPACITY];
} FrameCache;

static FrameCache frames[2];

static inline uint16_t from_bgr(unsigned v) {
    if (surface_bgr) {
        return (uint16_t)v;
    }
    return ((v & 31) << 11) | ((v & 992) << 1) | ((v >> 9) & 62) | 1;
}

static inline unsigned to_bgr(unsigned v) {
    if (surface_bgr) {
        return v;
    }
    return ((v >> 11) & 31) | ((v >> 1) & 992) | ((v & 62) << 9);
}

static inline unsigned be16(const uint8_t *p) {
    return ((unsigned)p[0] << 8) | p[1];
}

static inline unsigned be32(const uint8_t *p) {
    return ((unsigned)p[0] << 24) | ((unsigned)p[1] << 16) | ((unsigned)p[2] << 8) | p[3];
}

static inline unsigned le32(const uint8_t *p) {
    return p[0] | ((unsigned)p[1] << 8) | ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
}

static inline unsigned blend(unsigned src, unsigned dst, unsigned c) {
    return ki_fighter_body_blend(src, dst, c);
}

static const uint8_t *load_group(unsigned player, const KiFighterGroup *group) {
    GroupSlot *victim = &slots[player][0];
    for (unsigned i = 0; i < GROUP_SLOTS; ++i) {
        GroupSlot *s = &slots[player][i];
        if (s->group && s->group->offset == group->offset) {
            s->stamp = ++serial;
            return s->data;
        }
        if (!s->group || s->stamp < victim->stamp) {
            victim = s;
        }
    }
    uint64_t start = ki_ticks();
    ki_assert(group->bytes <= KI_BODY_GROUP_CAPACITY, "Body group exceeds lossless cache capacity");
    assert(ki_asset_seek(stream_handle, group->offset, SEEK_SET) >= 0);
    assert(ki_asset_read(victim->data, 1, group->bytes, stream_handle) == (int)group->bytes);
    unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
    ki_fighters_last_transfer_us += elapsed;
    ki_fighters_last_transfer_bytes += group->bytes;
    ki_fighters_transfer_total_bytes += group->bytes;
    ++ki_fighters_cache_misses;
    if (elapsed > ki_fighters_max_transfer_us) {
        ki_fighters_max_transfer_us = elapsed;
    }
    victim->group = group;
    victim->stamp = ++serial;
    return victim->data;
}

/* An effect group is consumed synchronously before another lookup. Keep the
 * complete original packed group; eviction affects transfers, never pixels or
 * animation. Platforms without a cache budget retain the resident bank. */
static const uint8_t *load_effect_group(const KiFighterGroup *group) {
#if KI_FIGHTER_EFFECT_CACHE_SLOTS > 0
    ki_assert(group->bytes && group->bytes <= effect_group_capacity,
              "Fighter effect exceeds lossless cache capacity");
    GroupSlot *victim = &effect_slots[0];
    for (unsigned i = 0; i < KI_FIGHTER_EFFECT_CACHE_SLOTS; ++i) {
        GroupSlot *s = &effect_slots[i];
        if (s->group && s->group->offset == group->offset && s->group->bytes == group->bytes) {
            s->stamp = ++serial;
            return s->data;
        }
        if (!s->group || s->stamp < victim->stamp) {
            victim = s;
        }
    }
    uint64_t start = ki_ticks();
    assert(ki_asset_seek(effect_stream_handle, group->offset, SEEK_SET) >= 0);
    assert(ki_asset_read(victim->data, 1, group->bytes, effect_stream_handle) == (int)group->bytes);
    unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
    ki_fighters_last_transfer_us += elapsed;
    ki_fighters_last_transfer_bytes += group->bytes;
    ki_fighters_transfer_total_bytes += group->bytes;
    ++ki_fighters_cache_misses;
    if (elapsed > ki_fighters_max_transfer_us) {
        ki_fighters_max_transfer_us = elapsed;
    }
    victim->group = group;
    victim->stamp = ++serial;
    return victim->data;
#else
    return effects + group->offset;
#endif
}

static unsigned frame_offset(const uint8_t *raw, unsigned frame, unsigned count) {
    if (!frame) {
        frame = 1;
    }
    if (frame > count) {
        frame = count;
    }
    unsigned size = le32(raw + 4), off = le32(raw + 4 + frame * 4);
    while (off == size && frame > 1) {
        off = le32(raw + 4 + (--frame) * 4);
    }
    assert(off < size);
    return off;
}

static void prepare_frame(unsigned player) {
    unsigned group_id = visual_group[player];
    assert(group_id < 200);
    unsigned character = visual_character[player];
    assert(character < KI_FIGHTER_ASSET_CHARACTERS);
    const KiFighterGroup *group = visual_cinematic[player]
                                      ? &ki_cinematics[character][visual_cinematic[player] - 1].body
                                      : &ki_fighter_groups[character][group_id];
    ki_assert(group->body_rle, "Non-body effect group %u selected as a fighter", group_id);
    const uint8_t *raw_group = load_group(player, group);
    unsigned off = frame_offset(raw_group, visual_frame[player], group->frames);
    FrameCache *f = &frames[player];
    f->shadow_bytes = ki_fighter_frame_bytes(raw_group, group->frames, off);
    if (f->group_offset == group->offset && f->frame_offset == off && f->raw) {
        f->raw = raw_group + off;
        return;
    }
    uint64_t start = ki_ticks();
    const uint8_t *raw = raw_group + off, *p = raw + 8;
    f->raw = raw;
    f->group_offset = group->offset;
    f->frame_offset = off;
    f->origin_x = (int16_t)ki_shadow_le16(raw);
    f->origin_y = (int16_t)ki_shadow_le16(raw + 2);
    f->width = ki_shadow_le16(raw + 4);
    f->height = ki_shadow_le16(raw + 6);
    f->run_count = f->color_count = 0;
    for (int row = 0; row < f->height; ++row) {
        const uint8_t *end = p + *p;
        ++p;
        int x = 0;
        while (p < end) {
            unsigned flags = p[0], skip = p[1], n = p[2];
            x += skip;
            assert(n && f->run_count < KI_BODY_RUN_CAPACITY &&
                   f->color_count + n <= KI_BODY_COLOR_CAPACITY);
            SpriteRun *r = &f->runs[f->run_count++];
            *r = (SpriteRun){x,
                             row,
                             n,
                             flags,
                             f->color_count,
                             palette_bgr[character][p[3] >> 1],
                             palette_bgr[character][p[2 + n] >> 1],
                             0};
            for (unsigned j = 0; j < n; ++j) {
                f->colors[f->color_count++] = palette_rgba[character][p[3 + j] >> 1];
            }
            x += n;
            p += 3 + n;
        }
        assert(p == end);
    }
    unsigned elapsed = ki_ticks_to_us(ki_ticks() - start);
    ki_fighters_last_decode_us += elapsed;
    ki_fighters_prepare_us += elapsed;
}

void ki_fighters_init(void) {
    surface_bgr = 0; /* Cached body colors always use the ordinary RGBA format. */
    uint64_t start = ki_ticks();
    stream_handle = ki_asset_open("/fighter-stream.bin");
    assert(stream_handle >= 0);
    uint8_t header[16];
    assert(ki_asset_read(header, 1, sizeof(header), stream_handle) == sizeof(header));
    ki_assert(!memcmp(header, "KIFB", 4) && be32(header + 4) == KI_FIGHTER_ASSET_VERSION &&
                  be32(header + 8) == KI_FIGHTER_ASSET_CHARACTERS &&
                  be32(header + 12) == KI_BODY_STREAM_BYTES,
              "Incompatible fighter body bank");
    uint8_t palettes[KI_FIGHTER_ASSET_CHARACTERS * 256];
    assert(ki_asset_read(palettes, 1, sizeof(palettes), stream_handle) == sizeof(palettes));
    for (unsigned p = 0; p < KI_FIGHTER_ASSET_CHARACTERS; ++p) {
        for (unsigned i = 0; i < 128; ++i) {
            unsigned c = be16(palettes + p * 256 + i * 2) & 0x7fff;
            palette_bgr[p][i] = c;
            palette_rgba[p][i] = from_bgr(c);
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < GROUP_SLOTS; ++i) {
            slots[p][i].data = malloc(KI_BODY_GROUP_CAPACITY);
            assert(slots[p][i].data);
        }
    }
    unsigned effect_resident_bytes;
#if KI_FIGHTER_EFFECT_CACHE_SLOTS > 0
    effect_stream_handle = ki_asset_open("/fighter-effects.bin");
    assert(effect_stream_handle >= 0);
    uint8_t effect_header[16], gradients[14 * 64];
    assert(ki_asset_read(effect_header, 1, sizeof(effect_header), effect_stream_handle) ==
           sizeof(effect_header));
    ki_assert(!memcmp(effect_header, "KIFE", 4) &&
                  be32(effect_header + 4) == KI_FIGHTER_ASSET_VERSION &&
                  be32(effect_header + 8) == KI_FIGHTER_ASSET_CHARACTERS &&
                  be32(effect_header + 12) == KI_EFFECT_STREAM_BYTES,
              "Incompatible fighter effect bank");
    assert(ki_asset_read(gradients, 1, sizeof(gradients), effect_stream_handle) ==
           sizeof(gradients));
    for (unsigned p = 0; p < 14; ++p) {
        for (unsigned i = 0; i < 32; ++i) {
            effect_palettes[p][i] = be16(gradients + p * 64 + i * 2) & 0x7fff;
        }
    }
    effect_group_capacity = 0;
    for (unsigned p = 0; p < KI_FIGHTER_ASSET_CHARACTERS; ++p) {
        for (unsigned i = 0; i < 200; ++i) {
            const KiFighterGroup *g = &ki_fighter_character_effect_groups[p][i];
            ki_assert(g->offset <= KI_EFFECT_STREAM_BYTES &&
                          g->bytes <= KI_EFFECT_STREAM_BYTES - g->offset,
                      "Fighter effect group exceeds bank");
            if (g->bytes > effect_group_capacity) {
                effect_group_capacity = g->bytes;
            }
        }
    }
    assert(effect_group_capacity);
    for (unsigned i = 0; i < KI_FIGHTER_EFFECT_CACHE_SLOTS; ++i) {
        effect_slots[i].data = malloc(effect_group_capacity);
        assert(effect_slots[i].data);
    }
    effect_resident_bytes =
        KI_FIGHTER_EFFECT_CACHE_SLOTS * effect_group_capacity + sizeof(effect_slots);
#else
    int size;
    effects = ki_asset_load("/fighter-effects.bin", &size);
    assert(effects && size == KI_EFFECT_STREAM_BYTES);
    ki_assert(!memcmp(effects, "KIFE", 4) && be32(effects + 4) == KI_FIGHTER_ASSET_VERSION &&
                  be32(effects + 8) == KI_FIGHTER_ASSET_CHARACTERS &&
                  be32(effects + 12) == KI_EFFECT_STREAM_BYTES,
              "Incompatible fighter effect bank");
    for (unsigned p = 0; p < 14; ++p) {
        for (unsigned i = 0; i < 32; ++i) {
            effect_palettes[p][i] = be16(effects + 16 + p * 64 + i * 2) & 0x7fff;
        }
    }
    effect_resident_bytes = size;
#endif
    ki_fighters_bytes = 2 * GROUP_SLOTS * KI_BODY_GROUP_CAPACITY + effect_resident_bytes +
                        sizeof(palette_bgr) + sizeof(palette_rgba) + sizeof(effect_palettes) +
                        sizeof(player_colors) + sizeof(player_gradients) +
                        sizeof(player_palette_active);
    ki_fighters_run_bytes = sizeof(frames);
    ki_fighters_load_us = ki_ticks_to_us(ki_ticks() - start);
}

void ki_fighters_palette(unsigned player, const uint16_t colors[128], const uint16_t gradient[32]) {
    assert(player < 2);
    player_palette_active[player] = colors && gradient;
    if (player_palette_active[player]) {
        memcpy(player_colors[player], colors, sizeof player_colors[player]);
        memcpy(player_gradients[player], gradient, sizeof player_gradients[player]);
    }
}

void ki_fighters_reset(void) {
    visual_finishing = NULL;
    memset(visual_render_flags, 0, sizeof visual_render_flags);
    memset(visual_glow_phase, 0, sizeof visual_glow_phase);
    memset(visual_cinematic, 0, sizeof(visual_cinematic));
    memset(visual_clip, 0, sizeof(visual_clip));
    memset(visual_palette, 0, sizeof(visual_palette));
    for (unsigned p = 0; p < 2; ++p) {
        ki_animation_reset(&animation[p], p);
        visual_group[p] = animation[p].group;
        visual_frame[p] = animation[p].frame;
        visual_glow[p] = 0;
    }
}

void ki_fighters_tick(const KiSimulation *sim) {
    visual_finishing = NULL;
    memset(visual_render_flags, 0, sizeof visual_render_flags);
    memset(visual_glow_phase, 0, sizeof visual_glow_phase);
    memset(visual_cinematic, 0, sizeof(visual_cinematic));
    memset(visual_clip, 0, sizeof(visual_clip));
    memset(visual_palette, 0, sizeof(visual_palette));
    for (unsigned p = 0; p < 2; ++p) {
        visual_glow_override[p] = 0;
        const KiFighter *f = &sim->fighters[p];
        visual_character[p] = f->character;
        ki_animation_tick(&animation[p], p, f);
        visual_group[p] = f->action_visual ? f->action_group : animation[p].group;
        visual_frame[p] = f->action_visual ? f->action_frame : animation[p].frame;
        visual_glow[p] =
            f->action_visual
                ? f->action_glow
                : (f->animation >= KI_ANIM_CROUCH ? f->motion_glow
                   : f->character == KI_CHARACTER_CINDER
                       ? (visual_group[p] ? visual_group[p] : 199)
                       : ((f->character == 1 || f->character == 4) && visual_group[p] == 1 ? 1
                                                                                           : 0));
    }
}

void ki_fighters_present(const KiGame *g) {
    visual_finishing = &g->combat.finishing;
    for (unsigned p = 0; p < 2; ++p) {
        KiFighterVisual v = ki_game_visual(g, p);
        visual_group[p] = v.group;
        visual_frame[p] = v.frame;
        visual_glow[p] = v.glow;
        visual_clip[p] = g->combat.commands[p].body_clip;
        visual_render_flags[p] = g->combat.commands[p].render_flags;
        visual_glow_phase[p] = g->combat.commands[p].glow_phase;
        visual_glow_override[p] = g->combat.commands[p].glow_override;
        visual_palette[p] =
            g->combat.commands[p].morph_character ? g->combat.commands[p].body_palette : 0;
        visual_cinematic[p] =
            v.group < 200 ? g->combat.finishing.groups[g->simulation.fighters[p].character][v.group]
                          : 0;
    }
}

unsigned ki_fighter_group(unsigned p) {
    return visual_group[p];
}

static void tint_pixels(KiSurface *frame, unsigned delta) {
    surface_bgr = KI_SURFACE_BGR(frame);
    uint16_t *p = ki_cpu_address(frame->buffer);
    ki_cpu_read_begin(p, 320 * 240 * 2);
    uint64_t sub = (uint64_t)delta * UINT64_C(0x0001000100010001);
    const uint64_t lanes = UINT64_C(0x7bdf7bdf7bdf7bdf);
    for (unsigned i = 0; i < 320 * 240; i += 4) {
        if (!ki_feedback_region_row((int)(i / 320))) {
            continue;
        }
        uint64_t src = 0;
        for (unsigned j = 0; j < 4; ++j) {
            src |= (uint64_t)to_bgr(p[i + j]) << (16 * j);
        }
        uint64_t out = src - sub, carry = ~(((src ^ sub) ^ out) | lanes);
        out += ~(carry | lanes);
        out &= carry - (carry >> 5);
        for (unsigned j = 0; j < 4; ++j) {
            p[i + j] = from_bgr((out >> (16 * j)) & (surface_bgr ? 65535 : 32767));
        }
    }
    ki_cpu_write_end(p, 320 * 240 * 2);
}

/* 017e4/0153c subtract packed pixels before the actors; borrows between
 * pixels are kept, as in the arcade. */
void ki_fighters_tint(KiSurface *frame, const KiFinishingState *f, unsigned danger) {
    unsigned level = f->tint, mask = f->tint_mask;
    if (level > 32) {
        return;
    }
    if (!level && !f->tint_target) {
        if (!danger) {
            return;
        }
        /* 0180c..01840: triangular green/red subtraction before actor drawing. */
        level = danger & 63;
        if (level >= 32) {
            level ^= 63;
        }
        mask = 0x7fe0;
    }
    tint_pixels(frame, ki_fighter_tint_delta(level, mask));
}

void ki_fighters_tint_after_actors(KiSurface *frame, const KiFinishingState *f) {
    tint_pixels(frame, ki_fighter_tint_delta(f->tint, f->tint_mask));
}

unsigned ki_fighter_frame(unsigned p) {
    return visual_frame[p];
}

/* 015ec: after the actor/particle pass, blue-channel saturating packed add;
 * levels29..31 replace the framebuffer with the original BGR555 value. */
void ki_fighters_flash(KiSurface *frame, unsigned level) {
    surface_bgr = KI_SURFACE_BGR(frame);
    if (!level) {
        return;
    }
    uint16_t *p = ki_cpu_address(frame->buffer);
    ki_cpu_read_begin(p, 320 * 240 * 2);
    uint64_t add = (uint64_t)level * UINT64_C(0x0001000100010001);
    const uint64_t lanes = UINT64_C(0x8420842084208420);
    for (unsigned i = 0; i < 320 * 240; i += 4) {
        if (!ki_feedback_region_row((int)(i / 320))) {
            continue;
        }
        uint64_t out = add;
        if (level < 29) {
            uint64_t src = 0;
            for (unsigned j = 0; j < 4; ++j) {
                src |= (uint64_t)to_bgr(p[i + j]) << (16 * j);
            }
            out = src + add;
            uint64_t carry = ((src ^ add) ^ out) & lanes;
            out |= carry - (carry >> 5);
        }
        for (unsigned j = 0; j < 4; ++j) {
            p[i + j] = from_bgr((out >> (16 * j)) & (surface_bgr ? 65535 : 32767));
        }
    }
    ki_cpu_write_end(p, 320 * 240 * 2);
}

static inline void edge(uint16_t *pixels, int x, int y, unsigned color, unsigned cov) {
    if (!cov || (unsigned)x >= 320 || (unsigned)y >= 240 || !ki_feedback_region_row(y)) {
        return;
    }
    uint16_t *dst = &pixels[y * 320 + x];
    *dst = from_bgr(blend(color, to_bgr(*dst), cov));
}

static void draw_fighter(uint16_t *pixels, const KiFighter *fighter, unsigned player) {
    const FrameCache *f = &frames[player];
    int dir = fighter->facing;
    unsigned scale = fighter->projection_scale ? fighter->projection_scale : 4096;
    unsigned sx = fighter->sprite_scale_x ? (scale * fighter->sprite_scale_x) >> 12 : scale;
    unsigned sy = fighter->sprite_scale_y ? (scale * fighter->sprite_scale_y) >> 12 : scale;
    int x0 = (int)floorf(fighter->screen_x + 0.5f) - dir * f->origin_x;
    int y0 = (int)floorf(fighter->screen_y + 0.5f) + f->origin_y;
    int left = dir > 0 ? x0 : x0 - f->width + 1, right = dir > 0 ? x0 + f->width - 1 : x0;
    /* Boundary draws use the original run clipper and linear edge writes on
     * both color formats; the interior cache path has no neighboring row. */
    if (player_palette_active[player] || visual_palette[player] || surface_bgr || sx != 4096 ||
        sy != 4096 || visual_clip[player] || left <= 0 || right >= 319) {
        goto raw_body;
    }
    for (unsigned i = 0; i < f->run_count; ++i) {
        const SpriteRun *r = &f->runs[i];
        int y = y0 - r->row;
        if ((unsigned)y >= 240 || !ki_feedback_region_row(y)) {
            continue;
        }
        int x = x0 + dir * r->x;
        const uint16_t *src = f->colors + r->color_index;
        edge(pixels, x - dir, y, r->first_bgr, (r->flags >> 1) & 3);
        if (x >= 0 && x < 320 && x + dir * (r->length - 1) >= 0 &&
            x + dir * (r->length - 1) < 320) {
            uint16_t *dst = &pixels[y * 320 + x];
            if (dir == 1) {
                memcpy(dst, src, r->length * 2);
            } else {
                for (unsigned j = 0; j < r->length; ++j) {
                    dst[-(int)j] = src[j];
                }
            }
        } else {
            for (unsigned j = 0; j < r->length; ++j) {
                int dx = x + dir * j;
                if ((unsigned)dx < 320) {
                    pixels[y * 320 + dx] = src[j];
                }
            }
        }
        edge(pixels, x + dir * r->length, y, r->last_bgr, (r->flags >> 4) & 3);
    }
    return;
raw_body: {
    uint16_t override[128];
    const uint16_t *colors = player_palette_active[player] ? player_colors[player]
                                                           : palette_bgr[visual_character[player]];
    if (visual_palette[player]) {
        unsigned palette = visual_palette[player] & 127;
        ki_assert(source_palettes && palette < source_palette_count,
                  "Morph original body palette unavailable");
        for (unsigned i = 0; i < 128; ++i) {
            override[i] = (visual_palette[player] & 128) && i < 120
                              ? (i >> 2) * 0x421
                              : ki_fx_le16(source_palettes + palette * 256 + i * 2);
        }
        colors = override;
    }
    KiHitEffectVisual v = {
        fighter->projection_scale ? fighter->screen_x_q16 : (int32_t)(fighter->screen_x * 65536.0f),
        fighter->projection_scale ? fighter->screen_y_q16 : (int32_t)(fighter->screen_y * 65536.0f),
        sx,
        sy,
        dir,
        0};
    ki_hit_effect_draw_rect_raw(pixels, &v, f->raw, colors, visual_clip[player] & 65535,
                                visual_clip[player] >> 16 ? visual_clip[player] >> 16 : 320,
                                body_bottom);
    return;
}
}

void ki_fighters_draw_begin(KiSurface *frame, const KiSimulation *sim) {
    surface_bgr = KI_SURFACE_BGR(frame);
    ki_fighters_last_transfer_us = ki_fighters_last_decode_us = ki_fighters_last_transfer_bytes = 0;
    for (unsigned p = 0; p < 2; ++p) {
        visual_character[p] = sim->fighters[p].character;
        prepare_frame(p);
    }
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    ki_cpu_read_begin(pixels, 320 * 240 * 2);
    for (unsigned rank = 0; rank < 2; ++rank) {
        unsigned p = KI_SURFACE_FIGHTER_GROUND_REVERSE(frame) ? 1 - rank : rank;
        if (sim->fighters[p].shadow_hidden || (visual_render_flags[p] & 2)) {
            continue;
        }
        if (KI_SURFACE_HAS_FIGHTER_GROUND(frame)) {
            uint16_t override[128];
            const uint16_t *colors =
                player_palette_active[p] ? player_colors[p] : palette_bgr[visual_character[p]];
            if (visual_palette[p]) {
                unsigned palette = visual_palette[p] & 127;
                ki_assert(source_palettes && palette < source_palette_count,
                          "Ground body palette unavailable");
                for (unsigned i = 0; i < 128; ++i) {
                    override[i] = (visual_palette[p] & 128) && i < 120
                                      ? (i >> 2) * 0x421
                                      : ki_shadow_le16(source_palettes + palette * 256 + i * 2);
                }
                colors = override;
            }
            if (KI_SURFACE_FIGHTER_GROUND(frame, pixels, &sim->fighters[p], frames[p].raw,
                                          frames[p].shadow_bytes, colors)) {
                continue;
            }
        }
        const KiSpriteFrame metadata = {
            .raw_offset = 0, .raw_bytes = frames[p].shadow_bytes, .reserved = 1};
        ki_shadow_draw_stage(pixels, &sim->fighters[p], &metadata, frames[p].raw, sim->stage);
    }
}

void ki_fighters_draw_player(KiSurface *frame, const KiSimulation *sim, unsigned p) {
    assert(p < 2);
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    /*14798 ->01e78 ->01e5c: stage-specific bottom bound hides the victim
     * behind the landing foreground. Ordinary actors use the full viewport. */
    body_bottom = sim->stage_fall_scene.disabled
                      ? (unsigned)ki_projected_fall_parameters(sim->stage)->body_mode
                      : 240;
    unsigned character = sim->fighters[p].character;
    if (KI_RENDER_FX_ALLOW(KI_RENDER_FX_FIGHTER_GLOW) && visual_glow[p] &&
        !(visual_render_flags[p] & 4) && visual_glow_phase[p] != 0x5f) {
        uint64_t extra_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_FIGHTER_GLOW, character);
        unsigned id = visual_glow[p];
        assert(id < 200);
        const KiFighterGroup *g = &ki_fighter_character_effect_groups[character][id];
        if (visual_cinematic[p]) {
            const KiFighterGroup *cinematic_glow =
                &ki_cinematics[character][visual_cinematic[p] - 1].glow;
            if (cinematic_glow->frames && cinematic_glow->actual_group == id) {
                g = cinematic_glow;
            }
        }
        ki_assert(g->frames, "Missing fighter additive group");
        /* Additive and body layers share projection, fractional origin and clipping. */
        const KiFighter *f = &sim->fighters[p];
        unsigned scale = f->projection_scale ? f->projection_scale : 4096;
        KiHitEffectVisual v = {f->screen_x_q16,
                               f->screen_y_q16,
                               f->sprite_scale_x ? (scale * f->sprite_scale_x) >> 12 : scale,
                               f->sprite_scale_y ? (scale * f->sprite_scale_y) >> 12 : scale,
                               f->facing,
                               1};
        const uint8_t *raw = load_effect_group(g);
        const uint16_t *gradient = ki_fighter_additive_palette(
            character, visual_palette[p], visual_cinematic[p], visual_glow_override[p],
            effect_palettes, player_palette_active[p] ? player_gradients[p] : NULL);
        uint16_t faded[32];
        gradient = ki_fighter_glow_gradient(gradient, visual_glow_phase[p], faded);
        ki_hit_effect_draw_rect_raw(pixels, &v, raw + frame_offset(raw, visual_frame[p], g->frames),
                                    gradient, visual_clip[p] & 65535,
                                    visual_clip[p] >> 16 ? visual_clip[p] >> 16 : 320, body_bottom);
        KI_RENDER_FX_END(KI_RENDER_FX_FIGHTER_GLOW, character, extra_start);
    }
    if (!(visual_render_flags[p] & 1)) {
        draw_fighter(pixels, &sim->fighters[p], p);
    } else if (visual_render_flags[p] & 8) {
        ki_shadow_body(pixels, &sim->fighters[p], frames[p].raw, frames[p].shadow_bytes);
    }
}

void ki_fighters_draw_projectile(KiSurface *frame, const KiEffect *e) {
    surface_bgr = KI_SURFACE_BGR(frame);
    if (!e->frame) {
        return;
    }
    unsigned p = e->character;
    assert(p < KI_FIGHTER_ASSET_CHARACTERS && e->owner < 2);
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    KiHitEffectVisual v = {e->sx,
                           e->sy,
                           e->stretch_x ? (e->scale * e->stretch_x) >> 12 : e->scale,
                           e->stretch_y ? (e->scale * e->stretch_y) >> 12 : e->scale,
                           e->facing,
                           1};
    const bool pose_copy = e->type == 30;
    const unsigned glow_phase = pose_copy ? e->glow_phase : 0;
    if (KI_RENDER_FX_ALLOW(KI_RENDER_FX_PROJECTILE_GLOW) && e->glow < 200 && e->glow &&
        e->glow != 96 && (!pose_copy || !(e->render_flags & 4)) && glow_phase != 0x5f) {
        uint64_t extra_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_PROJECTILE_GLOW, p);
        assert(e->color < 14);
        const KiFighterGroup *g = &ki_fighter_character_effect_groups[p][e->glow];
        unsigned cinematic = ki_fighter_effect_cinematic(visual_finishing, e, e->glow);
        if (cinematic && ki_cinematics[p][cinematic - 1].glow.frames) {
            g = &ki_cinematics[p][cinematic - 1].glow;
        }
        const uint8_t *raw = load_effect_group(g);
        uint16_t faded[32];
        const uint16_t *palette =
            ki_fighter_glow_gradient(effect_palettes[e->color], glow_phase, faded);
        const int right = pose_copy ? e->body_clip >> 16 : 0;
        ki_hit_effect_draw_bounds_raw(pixels, &v, raw + frame_offset(raw, e->frame, g->frames),
                                      palette, 0, right ? right : 320);
        KI_RENDER_FX_END(KI_RENDER_FX_PROJECTILE_GLOW, p, extra_start);
    }
    /* Original actor95 bit0 omits the body; additive glow is independent. */
    if (e->render_flags & 1) {
        return;
    }
    uint64_t body_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_PROJECTILE_BODY, p);
    unsigned cinematic = ki_fighter_effect_cinematic(visual_finishing, e, e->group);
    if (e->type == 32) {
        cinematic = e->kind;
    }
    const KiFighterGroup *g =
        cinematic ? &ki_cinematics[p][cinematic - 1].body : &ki_fighter_groups[p][e->group];
    const uint8_t *raw = load_group(e->owner, g);
    v.additive = 0;
    /* 01c78 retains sentinel96 in s6 and skips the separate glow lookup.
     * 107a8 then selects1180c for the body itself, using actor8E palette. */
    if (e->glow == 96) {
        ki_assert(g->additive_rle && e->color < 14, "Additive projectile body unavailable");
        const uint16_t *palette = effect_palettes[e->color];
        uint16_t faded[32];
        if (e->type == 18 && e->kind == 11 && e->flame_fade) {
            unsigned shift = (e->flame_fade & 0x3e) >> 1;
            for (unsigned i = 0; i < 32; ++i) {
                faded[i] = i < shift ? 0 : palette[i - shift];
            }
            palette = faded;
        }
        v.additive = 1;
        ki_hit_effect_draw_bounds_raw(pixels, &v, raw + frame_offset(raw, e->frame, g->frames),
                                      palette, e->body_clip & 65535,
                                      e->body_clip >> 16 ? e->body_clip >> 16 : 320);
        KI_RENDER_FX_END(KI_RENDER_FX_PROJECTILE_BODY, p, body_start);
        return;
    }
    ki_assert(g->body_rle, "Projectile body group unavailable");
    uint16_t override[128];
    const uint16_t *colors = (player_palette_active[e->owner] && visual_character[e->owner] == p)
                                 ? player_colors[e->owner]
                                 : palette_bgr[p];
    if (e->type == 32) {
        unsigned palette = e->palette & 127;
        ki_assert(source_palettes && palette < source_palette_count,
                  "Copied fighter palette unavailable");
        for (unsigned i = 0; i < 128; ++i) {
            override[i] = (e->palette & 128) && i < 120
                              ? (i >> 2) * 0x421
                              : ki_fx_le16(source_palettes + palette * 256 + i * 2);
        }
        colors = override;
    } else if ((e->type == 18 || e->type == 19 || e->type == 31) && e->palette) {
        ki_assert(source_palettes && e->palette <= source_palette_count,
                  "Projectile original body palette unavailable");
        for (unsigned i = 0; i < 128; ++i) {
            override[i] = ki_fx_le16(source_palettes + (e->palette - 1) * 256 + i * 2);
        }
        colors = override;
    }
    if (e->type == 31) {
        /* 01b90: palette67 gray ramp plus the source body's last eight colors.
         * This is an opaque silhouette, not additive blending or age fading. */
        for (unsigned i = 0; i < 120; ++i) {
            override[i] = (i >> 2) * 0x421;
        }
        memcpy(override + 120, colors + 120, 8 * sizeof(*colors));
        colors = override;
    }
    ki_hit_effect_draw_bounds_raw(pixels, &v, raw + frame_offset(raw, e->frame, g->frames), colors,
                                  e->body_clip & 65535,
                                  e->body_clip >> 16 ? e->body_clip >> 16 : 320);
    KI_RENDER_FX_END(KI_RENDER_FX_PROJECTILE_BODY, p, body_start);
}

void ki_fighters_draw_end(KiSurface *frame) {
    ki_cpu_write_end(ki_cpu_address(frame->buffer), 320 * 240 * 2);
}

void ki_fighters_draw_resource(KiSurface *frame, const KiParticle *p, const int32_t point[3]) {
    surface_bgr = KI_SURFACE_BGR(frame);
    /* 02538/025b4: group150, phase/4 and original body palette13 or37.
     * A just-created skull is not projected/drawn until its next update. */
    if (!(p->color & 128) || !KI_RENDER_FX_ALLOW(KI_RENDER_FX_RESOURCE)) {
        return;
    }
    uint64_t extra_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_RESOURCE, p->resource_owner);
    unsigned palette = p->color & 127;
    ki_assert(palette == 13 || palette == 37, "Resource palette unavailable");
    const KiFighterGroup *g = &ki_fighter_groups[KI_CHARACTER_SPINAL][150];
    const uint8_t *raw = load_group(p->resource_owner, g);
    unsigned slot = (p->phase >> 2) + 1;
    KiHitEffectVisual v = {point[0], point[1], point[2] >> 9, point[2] >> 9, 1, 0};
    ki_hit_effect_draw_raw(ki_cpu_address(frame->buffer), &v,
                           raw + frame_offset(raw, slot, g->frames),
                           palette_bgr[palette == 13 ? KI_CHARACTER_SPINAL : KI_CHARACTER_CINDER]);
    KI_RENDER_FX_END(KI_RENDER_FX_RESOURCE, p->resource_owner, extra_start);
}

void ki_fighters_draw(KiSurface *frame, const KiSimulation *sim) {
    ki_fighters_draw_begin(frame, sim);
    for (int p = 1; p >= 0; --p) {
        ki_fighters_draw_player(frame, sim, p);
    }
    ki_fighters_draw_end(frame);
}
