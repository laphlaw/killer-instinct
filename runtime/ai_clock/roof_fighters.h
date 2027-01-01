#pragma once
#include "runtime/ai_clock/castle_display.h"

typedef void (*KiRoofObserveDraw)(unsigned site, int x, int y, unsigned scale, unsigned cycles);

/* 14CF4 to 14CFC. READY only, two low-altitude fighters, optional
 * Cinder glow and group 200 embers. The order index was captured
 * before the actors ran. Verify the displayed order after 1A20. */
static inline unsigned roof_fighters(const KiGame *g, const KiCastleBanks *banks, unsigned prior,
                                     KiRoofObserveDraw observe) {
    const KiFighter *pair = g->simulation.fighters;
    unsigned a = pair[0].projection_scale, b = pair[1].projection_scale;
    unsigned gap = a < b ? b - a : a - b;
    bool separate = gap >= ((a + b) >> 5);
    unsigned front = g->effects.order[0];
    if (front > 1 || g->effects.order[1] != (front ^ 1) ||
        (separate && front != (unsigned)(a < b))) {
        return 0;
    }
    for (unsigned i = 2; i < 32; i++) {
        if (g->effects.actors[i].type) {
            return 0;
        }
    }
    KiCastleDisplay d = {.banks = banks};
    unsigned total = 5522 + (a < b) + 12 * separate + 3 * (separate && front != prior);
    for (unsigned i = 0; i < 2; i++) {
        const KiFighter *f = pair + i;
        KiFighterVisual v = ki_game_visual(g, i);
        if (f->character >= KI_FIGHTER_ASSET_CHARACTERS || v.group >= 200 || v.glow >= 200 ||
            f->projection_scale < 4 || f->projection_scale >= 4096 || f->shadow_height_q8 < 0 ||
            f->shadow_height_q8 >= 8192) {
            return 0;
        }
        const KiFighterGroup *group = &ki_fighter_groups[f->character][v.group];
        const uint8_t *raw = castle_display_bank(&d, group, false);
        KiCastleSprite o = {.x = (int32_t)(0u - (uint32_t)f->x_q8),
                            .sx = f->screen_x_q16,
                            .sy = f->screen_y_q16,
                            .scale = f->projection_scale,
                            .stretch = 4096,
                            .mirror = f->facing < 0};
        o.sy += (int64_t)f->shadow_height_q8 * ((288 * o.scale) >> 8) >> 4;
        unsigned cost =
            castle_display_call(&d, 2, KI_CASTLE_SHADE, o, 4096, raw, group->bytes, v.frame, false);
        if (observe) {
            observe(0x19e0, o.sx >> 8, o.sy >> 8, o.scale >> 1, cost);
        }
        total += cost - 2 * (v.frame == 1) - (v.frame == group->frames);
    }
    for (unsigned pass = 0; pass < 2; pass++) {
        if (pass) {
            for (unsigned j = 0; j < 2; j++) {
                unsigned i = front ^ 1 ^ j;
                const KiFighter *f = pair + i;
                KiFighterVisual v = ki_game_visual(g, i);
                KiCastleSprite o = {.sx = f->screen_x_q16,
                                    .sy = f->screen_y_q16,
                                    .scale = f->projection_scale,
                                    .stretch = 4096,
                                    .mirror = f->facing < 0};
                if (v.glow) {
                    const KiFighterGroup *glow =
                        &ki_fighter_character_effect_groups[f->character][v.glow];
                    unsigned cost = castle_display_call(&d, i, KI_CASTLE_GLOW, o, 4096,
                                                        castle_display_bank(&d, glow, true),
                                                        glow->bytes, v.frame, true);
                    if (observe) {
                        observe(0x1dd4, o.sx >> 8, o.sy >> 8, o.scale, cost);
                    }
                    total += 89 + cost;
                }
                const KiFighterGroup *group = &ki_fighter_groups[f->character][v.group];
                unsigned cost = castle_display_call(&d, i, KI_CASTLE_BODY, o, 4096,
                                                    castle_display_bank(&d, group, false),
                                                    group->bytes, v.frame, false);
                if (observe) {
                    observe(0x1e68, o.sx >> 8, o.sy >> 8, o.scale, cost);
                }
                total += cost;
            }
        }
        for (unsigned i = 0; i < KI_PARTICLES; i++) {
            const KiParticle *p = &g->effects.particles[i];
            if (!p->type) {
                continue;
            }
            if (p->type != 2 || banks->effects.size <= KI_FX_GROUP_200) {
                return 0;
            }
            int32_t q[3];
            ki_effects_project_point(&g->simulation, p->x, p->y, p->z, q);
            if ((q[2] >= (int)((a + b) << 8)) != pass) {
                continue;
            }
            KiCastleSprite o = {.sx = q[0], .sy = q[1], .scale = q[2] >> 10, .stretch = 4096};
            unsigned cost = castle_display_call(
                &d, 2, KI_CASTLE_GLOW, o, 4096, banks->effects.data + KI_FX_GROUP_200,
                banks->effects.size - KI_FX_GROUP_200, (p->phase >> 2) + 1, true);
            if (observe) {
                observe(0x2620, o.sx >> 8, o.sy >> 8, o.scale, cost);
            }
            total += 84 + cost;
        }
    }
    return d.failed ? 0 : total;
}

static inline unsigned roof_front_slot(const KiGame *game) {
    for (unsigned i = 0; i < 32; i++) {
        if (game->effects.order[i] < 2) {
            return i;
        }
    }
    return 32;
}

/* 1A20 scans past effects to the first fighter only when scales
 * separate. 2424 visits both particle lists, drawing each ember once. */
static inline bool roof_active_fighters(const KiGame *game, const KiCastleBanks *banks,
                                        unsigned prior, unsigned *duration) {
    unsigned pos = roof_front_slot(game);
    if (prior > 1 || pos == 32 || !banks || !banks->effects.data ||
        banks->effects.size < KI_FX_BYTES || !clock_rooftop_stage(game->simulation.stage)) {
        return false;
    }
    KiClockWork work = {0};
    KiCastleDisplay display = {.banks = banks, .work = &work};
    planar_display_work(&display, game);
    if (display.failed || work.display < 3) {
        return false;
    }
    unsigned a = game->simulation.fighters[0].projection_scale;
    unsigned b = game->simulation.fighters[1].projection_scale;
    unsigned gap = a < b ? b - a : a - b;
    unsigned total = work.display - 3 + (a < b);
    if (gap >= ((a + b) >> 5)) {
        if (game->effects.order[pos] != (a < b)) {
            return false;
        }
        total += 12 + 5 * pos + 3 * (prior != (a < b));
    }
    for (unsigned i = 0; i < KI_PARTICLES; i++) {
        const KiParticle *p = &game->effects.particles[i];
        if (!p->type) {
            continue;
        }
        if (p->type != 2) {
            return false;
        }
        int32_t q[3];
        ki_effects_project_point(&game->simulation, p->x, p->y, p->z, q);
        if (!q[2]) {
            return false;
        }
        KiCastleSprite o = {.sx = q[0], .sy = q[1], .scale = q[2] >> 10, .stretch = 4096};
        total += 84 + castle_display_call(&display, 2, KI_CASTLE_GLOW, o, 4096,
                                          banks->effects.data + KI_FX_GROUP_200,
                                          banks->effects.size - KI_FX_GROUP_200,
                                          (p->phase >> 2) + 1, true);
    }
    if (display.failed) {
        return false;
    }
    *duration = total;
    return true;
}
