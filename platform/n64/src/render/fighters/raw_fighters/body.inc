/* Fighter bodies and the draw passes that order them. Private section of raw_fighters.c. */

static inline void edge(uint16_t *pixels, int x, int y, unsigned color, unsigned cov) {
    if (!cov || (unsigned)x >= 320 || (unsigned)y >= 240 || !ki_feedback_region_row(y)) {
        return;
    }
    uint16_t *dst = &pixels[y * 320 + x];
    *dst = from_bgr(blend(color, to_bgr(*dst), cov));
}

static inline void draw_shadow_spans(uint16_t *pixels, const KiHitEffectVisual *v,
                                     const uint8_t *raw, const uint16_t *palette, int left,
                                     int right, int bottom);

/* Opcode 80 installs cinematic index 13 for the finishing fall.
 * The renderer stores a one-based cinematic selector. */
enum { KI_FINISHING_FALL_CINEMATIC = 14 };

#include "platform/n64/src/arenas/sky_platform/unity_body.h"

static void draw_fighter(uint16_t *pixels, const KiFighter *fighter, unsigned player,
                         unsigned stage, unsigned allow_selected_cache) {
    FrameCache *f = &frames[player];
    int dir = fighter->facing;
    unsigned scale = fighter->projection_scale ? fighter->projection_scale : 4096;
    unsigned sx = fighter->sprite_scale_x ? (scale * fighter->sprite_scale_x) >> 12 : scale;
    unsigned sy = fighter->sprite_scale_y ? (scale * fighter->sprite_scale_y) >> 12 : scale;
    int x0 = (int)floorf(fighter->screen_x + 0.5f) - dir * f->origin_x;
    int y0 = (int)floorf(fighter->screen_y + 0.5f) + f->origin_y;
    if (f->draw_sky_platform_unity) {
        ki_sky_platform_draw_unity_body(pixels, f,
                                        player_palette_active[player]
                                            ? player_colors[player]
                                            : palette_bgr[visual_character[player]],
                                        x0, y0, dir);
        return;
    }
    int left = dir > 0 ? x0 : x0 - f->width + 1, right = dir > 0 ? x0 + f->width - 1 : x0;
    /* Boundary draws use the original run clipper and linear edge writes on
     * both color formats; the interior cache path has no neighboring row. */
    bool selected_anchor = !player_palette_active[player] ||
                           selected_cache_anchor_origin(fighter, f->origin_x, f->origin_y, x0, y0);
    bool palette_raw =
        !f->colors_valid || f->selected_colors != player_palette_active[player] ||
        (player_palette_active[player] &&
         ((!allow_selected_cache && !(f->coliseum_rdp_eligible && f->backend_frame)) ||
          !selected_anchor || body_bottom < 240));
    if (palette_raw || visual_palette[player] || surface_bgr || sx != 4096 || sy != 4096 ||
        visual_clip[player] ||
        ((left <= 0 || right >= 319) &&
         !ki_fighter_draw_boundary_admit(player, x0, y0, dir,
                                         f->backend_frame && !palette_raw && selected_anchor &&
                                             !visual_palette[player] && !surface_bgr &&
                                             sx == 4096 && sy == 4096 && !visual_clip[player] &&
                                             body_bottom == 240 && !ki_feedback_region_mode))) {
        if (player_palette_active[player]) {
            ++palette_counts.selected_raw;
            if (!f->colors_valid) {
                ++palette_counts.invalid;
            }
            if (!selected_anchor) {
                ++palette_counts.anchor;
            }
        }
        goto raw_body;
    }
    if (player_palette_active[player]) {
        ++palette_counts.selected_cached;
    }
    if (!ki_feedback_region_mode && (!ki_resolution_prepared_half(player) || body_bottom == 240) &&
        (stage != KI1_STAGE_COLISEUM || f->coliseum_rdp_eligible) &&
        ki_platform_fighter_body_draw(pixels, player, x0, y0, dir)) {
        return;
    }
    if (f->backend_frame) {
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
    int clip_left = visual_clip[player] & 65535;
    int clip_right = visual_clip[player] >> 16 ? visual_clip[player] >> 16 : 320;
    if ((stage == KI1_STAGE_CANYON || stage == KI1_STAGE_CASTLE_ROOFTOP ||
         stage == KI1_STAGE_DESERT_ROOFTOP || stage == KI1_STAGE_SKY_PLATFORM ||
         stage == KI1_STAGE_COLISEUM ||
         (stage == KI1_STAGE_CHICAGO_ROOFTOP && ki_chicago_rooftop_fast_fighters)) &&
        !surface_bgr && !visual_cinematic[player] && body_bottom == 240 &&
        ((sx != 4096 || sy != 4096) || (stage == KI1_STAGE_COLISEUM && coliseum_body_scope)) &&
        (stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
                 stage == KI1_STAGE_DESERT_ROOFTOP || stage == KI1_STAGE_SKY_PLATFORM ||
                 stage == KI1_STAGE_COLISEUM
             ? ki_draw_coliseum_scaled_sprite(pixels, &v, f->raw, f->shadow_bytes, colors,
                                              clip_left, clip_right, body_bottom, &f->scaled_frame)
             : ki_draw_scaled_sprite_interior(pixels, &v, f->raw, f->shadow_bytes, colors,
                                              clip_left, clip_right, body_bottom,
                                              &f->scaled_frame))) {
        return;
    }
    if (visual_cinematic[player] == KI_FINISHING_FALL_CINEMATIC && sx != 4096 &&
        body_bottom == 240) {
        draw_shadow_spans(pixels, &v, f->raw, colors, clip_left, clip_right, body_bottom);
    } else {
        ki_hit_effect_draw_rect_raw(pixels, &v, f->raw, colors, clip_left, clip_right, body_bottom);
    }
    return;
}
}

static bool flat_fight_stage;

void ki_fighters_prepare_draw(KiSurface *frame, const KiSimulation *sim) {
    flat_fight_stage = ki_n64_fighter_palette_cache_stage(sim->stage);
    coliseum_body_stage = sim->stage == KI1_STAGE_COLISEUM;
    coliseum_body_allowed =
        coliseum_body_stage && coliseum_body_scope && !sim->stage_fall_scene.disabled;
    ki_platform_fighter_body_stage(sim->stage);
    surface_bgr = KI_SURFACE_BGR(frame);
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *f = &sim->fighters[p];
        unsigned scale = f->projection_scale ? f->projection_scale : 4096;
        unsigned sx = f->sprite_scale_x ? (scale * f->sprite_scale_x) >> 12 : scale;
        unsigned sy = f->sprite_scale_y ? (scale * f->sprite_scale_y) >> 12 : scale;
        ki_raw_prepare[p] =
            ((sim->stage == KI1_STAGE_CANYON || sim->stage == KI1_STAGE_CASTLE_ROOFTOP ||
              sim->stage == KI1_STAGE_DESERT_ROOFTOP || sim->stage == KI1_STAGE_SKY_PLATFORM ||
              sim->stage == KI1_STAGE_COLISEUM ||
              (sim->stage == KI1_STAGE_CHICAGO_ROOFTOP && ki_chicago_rooftop_fast_fighters)) &&
             (surface_bgr || sx != 4096 || sy != 4096)) ||
            (visual_cinematic[p] == KI_FINISHING_FALL_CINEMATIC && sx != 4096);
    }
    ki_fighters_last_transfer_us = ki_fighters_last_decode_us = ki_fighters_last_transfer_bytes = 0;
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *fighter = &sim->fighters[p];
        visual_character[p] = fighter->character;
        bool sky_platform_unity =
            ((sim->stage == KI1_STAGE_CANYON && player_palette_active[p]) ||
             sim->stage == KI1_STAGE_DESERT_ROOFTOP || sim->stage == KI1_STAGE_SKY_PLATFORM ||
             (sim->stage == KI1_STAGE_CHICAGO_ROOFTOP && ki_chicago_rooftop_fast_fighters)) &&
            !surface_bgr && !sim->stage_fall_scene.disabled && !ki_raw_prepare[p] &&
            !ki_feedback_region_mode && !visual_cinematic[p] && !visual_clip[p] &&
            !visual_palette[p] && (fighter->facing == 1 || fighter->facing == -1);
        prepare_frame(p, fighter, sky_platform_unity, KI_FIGHTER_PALETTE_CACHE_STAGE(sim->stage));
    }
}

static const KiSurface *prepared_frame;
static const KiSimulation *prepared_simulation;

/* This prepares fighter-owned state and index textures only. The backdrop
 * can still be in flight and draw_begin retains the framebuffer barrier. */
void ki_fighters_prepare_early(KiSurface *frame, const KiGame *game) {
    assert(!prepared_frame);
    ki_fighters_present(game);
    ki_fighters_prepare_draw(frame, &game->simulation);
    prepared_frame = frame;
    prepared_simulation = &game->simulation;
}

#include "platform/n64/src/arenas/chicago_rooftop/chicago_rooftop_ground_shadow.h"

void ki_fighters_draw_begin(KiSurface *frame, const KiSimulation *sim) {
    if (prepared_frame) {
        assert(prepared_frame == frame && prepared_simulation == sim);
        prepared_frame = NULL;
        prepared_simulation = NULL;
    } else {
        ki_fighters_prepare_draw(frame, sim);
    }
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    if (!coliseum_body_scope) {
        ki_cpu_read_begin(pixels, 320 * 240 * 2);
    }
    const bool shadows =
        sim->stage == KI1_STAGE_CANYON ? ki_n64_canyon_ground_shadows : fighter_ground_shadows;
    const bool shockwave_shadows =
        sim->stage == KI1_STAGE_COLISEUM && coliseum_body_scope &&
        ((visual_character[0] == KI_CHARACTER_GLACIUS && visual_group[0] == 71) ||
         (visual_character[1] == KI_CHARACTER_GLACIUS && visual_group[1] == 71));
    if (shadows) {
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
            if ((flat_fight_stage || (sim->stage == KI1_STAGE_COLISEUM && coliseum_body_scope)) &&
                !surface_bgr && !ki_feedback_region_mode && !sim->stage_fall_scene.disabled &&
                ki_coliseum_shadow_unit(pixels, &sim->fighters[p], frames[p].raw,
                                        frames[p].shadow_bytes, &frames[p].scaled_frame)) {
                continue;
            }
            if ((shockwave_shadows ||
                 (sim->stage >= KI1_STAGE_CHICAGO_ROOFTOP &&
                  sim->stage <= KI1_STAGE_SKY_PLATFORM) ||
                 sim->stage == KI1_STAGE_INDUSTRIAL_WAREHOUSE) &&
                !surface_bgr && !ki_feedback_region_mode && !sim->stage_fall_scene.disabled &&
                ki_chicago_rooftop_shadow_interior(pixels, &sim->fighters[p], frames[p].raw,
                                                   frames[p].shadow_bytes, &frames[p].scaled_frame,
                                                   shockwave_shadows ? 2048 : 3584,
                                                   sim->stage >= KI1_STAGE_CASTLE_ROOFTOP &&
                                                       sim->stage <= KI1_STAGE_DESERT_ROOFTOP)) {
                continue;
            }
            const KiSpriteFrame metadata = {
                .raw_offset = 0, .raw_bytes = frames[p].shadow_bytes, .reserved = 1};
            ki_shadow_draw_stage(pixels, &sim->fighters[p], &metadata, frames[p].raw, sim->stage);
        }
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
    /* Cinder's Mirage and Heatsink still draw the glow as the body disappears. */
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
        const uint16_t *gradient = ki_fighter_additive_palette(
            character, visual_palette[p], visual_cinematic[p], visual_glow_override[p],
            effect_palettes, player_palette_active[p] ? player_gradients[p] : NULL);
        uint16_t faded[32];
        gradient = ki_fighter_glow_gradient(gradient, visual_glow_phase[p], faded);
        const int left = visual_clip[p] & 65535;
        const int right = visual_clip[p] >> 16 ? visual_clip[p] >> 16 : 320;
        const bool chicago_rooftop_thunder =
            sim->stage == KI1_STAGE_CHICAGO_ROOFTOP && !sim->stage_fall_scene.disabled &&
            character == KI_CHARACTER_THUNDER && !visual_cinematic[p] &&
            g->offset == KI_THUNDER_GLOW_GROUP_OFFSET && g->bytes == KI_THUNDER_GLOW_GROUP_BYTES &&
            v.scale_x == 4096 && v.scale_y == 4096 && ki_n64_additive_rect_supported(&v);
        const bool large_ordinary_glow =
            !surface_bgr && !ki_feedback_region_mode && !visual_cinematic[p] &&
            !sim->stage_fall_ticks && !sim->stage_fall_scene.disabled &&
            (!visual_finishing || (!visual_finishing->type && !visual_finishing->scene.phase &&
                                   !visual_finishing->flash_draw)) &&
            frame->width == 320 && frame->height == 240 && frame->stride == 640;
        /* The Shockwave ender holds these two large poses through its hits. */
        const bool glacius_shockwave_glow =
            character == KI_CHARACTER_GLACIUS && id == 71 && !visual_cinematic[p] &&
            (visual_frame[p] == 10 || visual_frame[p] == 14) && ki_n64_additive_rect_supported(&v);
        if (character == KI_CHARACTER_GLACIUS && id == 71 && !visual_cinematic[p] &&
            visual_frame[p] >= 1 && visual_frame[p] <= 9 && ki_n64_additive_rect_supported(&v)) {
            /* Read both held poses and the emitted projectile during the windup.
             * The first draw completes any work skipped by a short windup. */
            unsigned next = visual_frame[p] < 6 ? 14 : 10;
            (void)load_body_frame(p, &ki_fighter_groups[character][71], next);
            if (visual_frame[p] == 8) {
                (void)load_body_frame(p, &ki_fighter_groups[character][99], 45);
                (void)load_effect_frame(&ki_fighter_character_effect_groups[character][99], 45);
            }
            const uint8_t *next_pose = load_effect_frame(g, next);
            (void)glacius_texture(p, next, next_pose, gradient, 64);
        }
        if (glacius_shockwave_glow) {
            const uint8_t *pose = load_effect_frame(g, visual_frame[p]);
            if (!glacius_texture_draw(pixels, p, &v, pose, gradient, left, right, body_bottom)) {
                ki_glacius_glow_draw(pixels, &v, pose, gradient, left, right, body_bottom);
            }
        } else if (flat_fight_stage || chicago_rooftop_thunder ||
                   (coliseum_body_scope && sim->stage == KI1_STAGE_COLISEUM && v.scale_x == 4096 &&
                    v.scale_y == 4096)) {
            ki_thunder_glow_or_unity(pixels, &v, g, visual_frame[p], gradient, left, right,
                                     body_bottom, large_ordinary_glow);
        } else {
            const uint8_t *pose = load_effect_frame(g, visual_frame[p]);
            const bool large_drawn =
                large_ordinary_glow &&
                ki_large_fighter_glow_draw(pixels, &v, pose, gradient, left, right, body_bottom);
            /* These original groups have bounded rows with many short runs.
             * Reuse their scaled column positions without changing the blend. */
            const bool bounded_glow = (character == KI_CHARACTER_ORCHID && id == 69) ||
                                      (sim->stage == KI1_STAGE_DESERT_ROOFTOP &&
                                       character == KI_CHARACTER_GLACIUS && id == 71) ||
                                      (g->offset == KI_THUNDER_GLOW_GROUP_OFFSET &&
                                       g->bytes == KI_THUNDER_GLOW_GROUP_BYTES);
            const bool mapped_glow = bounded_glow && !visual_cinematic[p] && body_bottom == 240;
            if (!large_drawn && (!mapped_glow || !ki_n64_additive_rect_mapped(
                                                     pixels, &v, pose, gradient, left, right))) {
                ki_n64_additive_rect_draw(pixels, &v, pose, gradient, left, right, body_bottom);
            }
        }
        KI_RENDER_FX_END(KI_RENDER_FX_FIGHTER_GLOW, character, extra_start);
    }
    if (!(visual_render_flags[p] & 1)) {
        draw_fighter(pixels, &sim->fighters[p], p, sim->stage,
                     KI_FIGHTER_PALETTE_CACHE_STAGE(sim->stage));
    } else if (visual_render_flags[p] & 8) {
        ki_shadow_body(pixels, &sim->fighters[p], frames[p].raw, frames[p].shadow_bytes);
    }
}
