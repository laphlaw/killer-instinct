#pragma once
#include "glacius_impact.h"
static KiShockwaveImpacts *shockwave_impacts;
static const KiShockwaveImpact *last_impact;
static surface_t shockwave_target;
static bool shockwave_attached;
static unsigned shockwave_backdrop[3];

/* Alpha blending can darken snow under a blue spark. Estimate the local
 * backdrop before the RDP starts this pass, so a faint channel preserves
 * nearby light instead of painting the dark end of the gradient. */
static void shockwave_sample_backdrop(const uint16_t *pixels, int cx, int cy) {
    unsigned r = 0, g = 0, b = 0;
    for (int dy = -8; dy <= 8; dy += 16) {
        int y = cy + dy;
        y = y < 0 ? 0 : y > 239 ? 239 : y;
        for (int dx = -8; dx <= 8; dx += 16) {
            int x = cx + dx;
            x = x < 0 ? 0 : x > 319 ? 319 : x;
            unsigned c = pixels[y * 320 + x];
            r += c >> 11;
            g += (c >> 6) & 31;
            b += (c >> 1) & 31;
        }
    }
    shockwave_backdrop[0] = r * 2;
    shockwave_backdrop[1] = g * 2;
    shockwave_backdrop[2] = b * 2;
}

static unsigned shockwave_channel(unsigned c, unsigned backdrop) {
    return c + ((255 - c) * backdrop >> 8);
}

static void shockwave_particle_end(void) {
    if (shockwave_attached) {
        rdpq_detach_wait();
        shockwave_attached = false;
        last_impact = NULL;
    }
}

static bool shockwave_particle_draw(uint16_t *pixels, const KiHitEffectVisual *v,
                                    const uint16_t *pal) {
    if (!shockwave_impacts || !projectile_impact.loaded || v->scale_x <= 0 || v->scale_x > 8192 ||
        v->scale_y != v->scale_x) {
        return false;
    }
    unsigned i = 0;
    while (i < SHOCKWAVE_FADES && shockwave_impacts->fades[i].palette &&
           shockwave_impacts->fades[i].palette != pal) {
        ++i;
    }
    if (i == SHOCKWAVE_FADES) {
        return false;
    }
    KiShockwaveImpact *impact = &shockwave_impacts->fades[i];
    if (impact->palette != pal) {
        /* Each fade shares the full-resolution indexed shape. IA16 stores
         * the white component and brightness, and the combiner restores the hue. */
        impact->hue = shockwave_tlut(impact->tlut, pal);
        impact->palette = pal;
        data_cache_hit_writeback(impact->tlut, sizeof impact->tlut);
    }
    if (!shockwave_impacts->shape_ready) {
        for (unsigned y = 0; y < 39; ++y) {
            for (unsigned x = 0; x < 40; ++x) {
                unsigned index = projectile_impact.index[y][x];
                shockwave_impacts->shape[(38 - y) * 40 + x] = index == 255 ? 0 : 1 + index / 2;
            }
        }
        shockwave_impacts->shape_ready = true;
        data_cache_hit_writeback(shockwave_impacts->shape, sizeof shockwave_impacts->shape);
    }
    if (!shockwave_attached) {
        shockwave_sample_backdrop(pixels, v->screen_x_q16 >> 16, v->screen_y_q16 >> 16);
        data_cache_writeback_invalidate_all();
        shockwave_target = surface_make_linear(pixels, FMT_RGBA16, 320, 240);
        rdpq_attach(&shockwave_target, NULL);
        rdpq_set_mode_standard();
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_filter(FILTER_POINT);
        rdpq_mode_dithering(DITHER_NONE_NONE);
        rdpq_mode_alphacompare(1);
        rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
        rdpq_mode_tlut(TLUT_IA16);
        rdpq_mode_combiner(RDPQ_COMBINER1((PRIM, ENV, TEX0, ENV), (0, 0, 0, TEX0)));
        rdpq_set_prim_color(RGBA32(255, 255, 255, 255));
        surface_t shape = surface_make_linear(shockwave_impacts->shape, FMT_CI8, 40, 39);
        rdpq_tex_upload(TILE0, &shape, NULL);
        shockwave_attached = true;
    }
    if (last_impact != impact) {
        uint32_t hue = impact->hue;
        rdpq_set_env_color(RGBA32(shockwave_channel(hue >> 24, shockwave_backdrop[0]),
                                  shockwave_channel((hue >> 16) & 255, shockwave_backdrop[1]),
                                  shockwave_channel((hue >> 8) & 255, shockwave_backdrop[2]), 255));
        rdpq_tex_upload_tlut(impact->tlut, 0, 36);
        last_impact = impact;
    }
    int xq = (v->screen_x_q16 >> 8) * 16 + 2048 - projectile_impact.origin_x * v->scale_x;
    int yq = (v->screen_y_q16 >> 8) * 16 + 2048 + projectile_impact.origin_y * v->scale_y;
    int x = xq >> 12, bottom = (yq >> 12) + 1, right = (xq + 40 * v->scale_x) >> 12;
    int top = bottom - (39 * v->scale_y >> 12);
    if (x < right && top < bottom) {
        rdpq_texture_rectangle_scaled(TILE0, x, top, right, bottom, 0, 0, 40, 39);
    }
    return true;
}

/* Resource sprites use a separate painter. Keep their pass on the CPU.
 * Type-2 particles already flush the batch in n64_draw_particle. */
static void shockwave_particle_stage(const KiSimulation *simulation, const KiEffectsState *state) {
    shockwave_impacts = NULL;
    if ((simulation->stage != KI1_STAGE_COLISEUM && simulation->stage != KI1_STAGE_BOXING_GYM &&
         simulation->stage != KI1_STAGE_MOUNTAIN_TEMPLE) ||
        surface_bgr || ki_feedback_region_mode) {
        return;
    }
    for (unsigned p = 0; p < 2; ++p) {
        const KiFighter *f = &simulation->fighters[p];
        if (f->character != KI_CHARACTER_GLACIUS || !f->action_visual || f->action_group != 71 ||
            f->action_glow != 71 || (f->action_frame != 10 && f->action_frame != 14)) {
            continue;
        }
        for (unsigned i = 0; i < KI_PARTICLES; ++i) {
            if (state->particles[i].type > 2) {
                return;
            }
        }
        shockwave_impacts = ki_n64_shockwave_impacts(p);
        return;
    }
}
