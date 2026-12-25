#pragma once

#include "platform/n64/src/arenas/arena_catalog.h"
#include "blood_visual_policy.h"
#include "projectile_impact_draw.h"
#include "scaled_additive_rgba.h"
#include "sky_particle_clip.h"
#include "status_trail_rows.h"
#include "core/simulation/flat_effect_projection.h"
#include "core/simulation/layered_effect_projection.h"
#include "core/stages.h"
#include "platform/n64/src/runtime/math_compat.h"

#include <stdlib.h>

unsigned ki_n64_omitted_shadows(const KiEffectsState *) __attribute__((weak));
#define KI_HIT_FX_OMITTED_SHADOWS(state)                                                           \
    (ki_n64_omitted_shadows ? ki_n64_omitted_shadows(state) : 0u)

/* Presentation policy for the KI1 N64 playable. Particle slots keep their
 * original indices throughout each lifetime. */
static unsigned blood_mode;

enum {
    DENSITY_HALF,
    DENSITY_ELIGIBLE,
    DENSITY_DRAWN,
    DENSITY_SKIPPED,
    DENSITY_IMPACT,
    DENSITY_RESOURCE,
    DENSITY_ODD_SKIPPED,
    DENSITY_EVEN_SKIPPED,
    DENSITY_COUNT
};

static unsigned density_counts[DENSITY_COUNT];
static KiGroup6Frame projectile_impact;
static bool flat_particle_gather, chicago_rooftop_effects, paired_particle_effects;
static bool native_impact_gather;
static KiFlatEffectCamera flat_particle_camera;
static const KiLayeredCamera *particle_layered_camera;
static KiLayeredProjection particle_projection;
static bool particle_projection_ready;
static KiSkyParticleClip sky_particle_clip;
static const KiParticle *sky_clip_particles;
static bool dense_impact_particles;
static uint32_t hidden_impact_trails;

static bool n64_particle_gather_arena(unsigned stage) {
    return ki_arena_spec(stage) != NULL;
}

void ki_n64_blood_mode(unsigned mode) {
    ki_assert(mode <= 2, "Invalid blood visual mode");
    blood_mode = mode;
}

unsigned ki_n64_blood_mode_get(void) {
    return blood_mode;
}

void ki_n64_ember_density_mode(unsigned half) {
    memset(density_counts, 0, sizeof density_counts);
    density_counts[DENSITY_HALF] = half != 0;
}

void ki_n64_ember_density_stats(unsigned out[8]) {
    memcpy(out, density_counts, sizeof density_counts);
}

static bool n64_particle_visible(unsigned type, unsigned slot) {
    if (type == 1) {
        ++density_counts[DENSITY_IMPACT];
        return true;
    }
    if (type == 3) {
        ++density_counts[DENSITY_RESOURCE];
        return true;
    }
    assert(type == 2);
    ++density_counts[DENSITY_ELIGIBLE];
    if (density_counts[DENSITY_HALF] && (slot & 1)) {
        ++density_counts[DENSITY_SKIPPED];
        ++density_counts[DENSITY_ODD_SKIPPED];
        return false;
    }
    ++density_counts[DENSITY_DRAWN];
    return true;
}

static bool n64_actor_visible(unsigned type, unsigned slot) {
    if (type == 26) {
        return !(hidden_impact_trails & (UINT32_C(1) << slot));
    }
    return type != 17 || (blood_mode != 2 && !(blood_mode == 1 && (slot & 1)));
}

#include "glacius_particles.h"

static void n64_draw_particle(unsigned type, uint16_t *pixels, const KiHitEffectVisual *visual,
                              const uint8_t *raw, const uint16_t *palette) {
    if (type == 1 && shockwave_particle_draw(pixels, visual, palette)) {
        return;
    }
    shockwave_particle_end();
    if (type != 1) {
        if (type == 2 && paired_particle_effects) {
            ki_n64_flat_additive_rect_draw(pixels, visual, raw, palette, 0, 320, 240);
        } else {
            ki_hit_effect_draw_raw(pixels, visual, raw, palette);
        }
    } else if (native_impact_gather) {
        if (visual->scale_x > 4096 || visual->scale_y > 4096) {
            if (!ki_group6_draw_large(pixels, visual, raw, palette, &projectile_impact)) {
                ki_n64_flat_additive_rect_draw(pixels, visual, raw, palette, 0, 320, 240);
            }
        } else {
            ki_group6_draw_flat(pixels, visual, raw, palette, &projectile_impact);
        }
    } else {
        ki_group6_draw(pixels, visual, raw, palette, &projectile_impact);
    }
}

/* The N64 projection has no per-surface callback. The effect state and camera
 * remain read-only between painter passes. */
#define KI_HIT_FX_REUSE_PARTICLE_PROJECTIONS 1

/* Keep separated wisps. An odd slot can be skipped only beside a retained
 * trail of the same color. */
static uint32_t overlapping_impact_trails(const KiEffectsState *state) {
    unsigned trails = 0;
    for (unsigned i = 2; i < 32; ++i) {
        const KiEffect *effect = &state->actors[i];
        trails += effect->type == 26 && effect->frame;
    }
    if (trails < 4) {
        return 0;
    }
    uint32_t hidden = 0;
    for (unsigned i = 3; i < 32; i += 2) {
        const KiEffect *effect = &state->actors[i];
        if (effect->type != 26 || !effect->frame) {
            continue;
        }
        for (unsigned j = 2; j < 32; j += 2) {
            const KiEffect *retained = &state->actors[j];
            if (retained->type == 26 && retained->frame && effect->palette == retained->palette &&
                effect->group == retained->group && abs(effect->sx - retained->sx) < 16 * 65536 &&
                abs(effect->sy - retained->sy) < 18 * 65536) {
                hidden |= UINT32_C(1) << i;
                break;
            }
        }
    }
    return hidden;
}

static void n64_prepare_impact_density(const KiSimulation *simulation,
                                       const KiEffectsState *state) {
    sky_clip_particles = NULL;
    hidden_impact_trails = 0;
    if (surface_bgr || KI_FX_BGR15_SURFACE || ki_feedback_region_mode || surface_x_offset ||
        simulation->stage_fall_scene.disabled || projection_surface->width != 320 ||
        projection_surface->height != 240 || projection_surface->stride != 320 * sizeof(uint16_t)) {
        dense_impact_particles = false;
        return;
    }
    const unsigned threshold = dense_impact_particles ? 32 : 64;
    unsigned impacts = 0;
    for (unsigned i = 0; i < KI_PARTICLES && impacts < threshold; ++i) {
        impacts += state->particles[i].type == 1;
    }
    if (simulation->stage == KI1_STAGE_SKY_PLATFORM && impacts >= 16 && projectile_impact.loaded) {
        sky_clip_particles = state->particles;
        sky_particle_clip_prepare(&sky_particle_clip, &simulation->projected_actor_camera,
                                  &projectile_impact);
    }
    /* Keep the same slots visible as a dense burst thins out. */
    dense_impact_particles = impacts >= threshold;
    if (dense_impact_particles) {
        hidden_impact_trails = overlapping_impact_trails(state);
    }
}

static void n64_particle_draw_stage(const KiSimulation *simulation, const KiEffectsState *state) {
    shockwave_particle_stage(simulation, state);
    unsigned stage = simulation->stage;
    particle_layered_camera = NULL;
    if (ki_effect_uses_actor_camera(stage)) {
        particle_layered_camera = &simulation->projected_actor_camera;
    } else if (ki_effect_uses_stage_camera(stage)) {
        particle_layered_camera = &simulation->stage_camera.camera;
    }
    particle_projection_ready = false;
    n64_prepare_impact_density(simulation, state);
    chicago_rooftop_effects =
        stage == KI1_STAGE_CHICAGO_ROOFTOP && !surface_bgr && !ki_feedback_region_mode;
    flat_particle_gather = n64_particle_gather_arena(stage);
    /* Scaled spark rows use the same gather on every native RGBA fight surface. */
    native_impact_gather = flat_particle_gather || chicago_rooftop_effects ||
                           (!surface_bgr && !KI_FX_BGR15_SURFACE && !ki_feedback_region_mode);
    paired_particle_effects =
        chicago_rooftop_effects || ((stage == KI1_STAGE_COLISEUM || flat_particle_gather) &&
                                    !surface_bgr && !ki_feedback_region_mode);
    group6_dense_impact = false;
    if (flat_particle_gather) {
        flat_particle_camera =
            ki_flat_effect_camera(simulation->camera_x_q8, simulation->camera_y_q8);
    } else if (!chicago_rooftop_effects) {
        return;
    }
    /* A young burst may revisit fully saturated pixels. Select the
     * alternate loop once before the original back and front passes. */
    unsigned young = 0;
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        const KiParticle *particle = &state->particles[i];
        if (particle->type == 1 && particle->phase <= 12 && ++young == 8) {
            group6_dense_impact = true;
            return;
        }
    }
}

static void n64_particle_project(const KiSimulation *simulation, int32_t x, int32_t y, int32_t z,
                                 int32_t point[3]) {
    if (particle_layered_camera) {
        /* All particles in both painter passes use this frame's camera. */
        if (!particle_projection_ready) {
            particle_projection = ki_layered_prepare_projection(particle_layered_camera);
            particle_projection_ready = true;
        }
        float position[3];
        ki_layered_effect_world_point(simulation->stage, x, y, z, position);
        point[0] = point[1] = 0;
        ki_layered_project_point(&particle_projection, position, point);
        return;
    }
    if (!flat_particle_gather) {
        particle_project(simulation, x, y, z, point);
        return;
    }
    float screen[3];
    ki_flat_effect_project(&flat_particle_camera, x, y, z, screen);
    for (unsigned i = 0; i < 3; ++i) {
        point[i] = (int32_t)ki_n64_lrintf(screen[i]);
    }
}

static bool n64_skip_particle_projection(unsigned type, unsigned slot) {
    if (type == 1 && ((dense_impact_particles && slot % 3 == 1) ||
                      (sky_clip_particles &&
                       sky_particle_outside(&sky_particle_clip, &sky_clip_particles[slot])))) {
        return true;
    }
    if (type != 2 || !density_counts[DENSITY_HALF] || !(slot & 1) ||
        !(flat_particle_gather || chicago_rooftop_effects)) {
        return false;
    }
    (void)n64_particle_visible(type, slot);
    return true;
}

#define KI_HIT_FX_DRAW_STAGE n64_particle_draw_stage
#define KI_HIT_FX_PARTICLE_PROJECT n64_particle_project
#define KI_HIT_FX_SKIP_PARTICLE_PROJECTION n64_skip_particle_projection
#define KI_HIT_FX_PREPARE_IMPACT(raw) ki_group6_load(&projectile_impact, (raw))
#define KI_HIT_FX_DRAW_PARTICLE n64_draw_particle
#define KI_HIT_FX_PARTICLE_VISIBLE n64_particle_visible
#define KI_HIT_FX_ACTOR_VISIBLE n64_actor_visible

static void n64_draw_transient(uint16_t *pixels, const KiHitEffectVisual *visual,
                               const uint8_t *raw, const uint16_t *palette, unsigned group) {
    if (group == 10 && draw_trail_rows(pixels, visual, raw, palette)) {
        return;
    }
    if (((flat_particle_gather && group == 6) || group == 10) &&
        ki_n64_additive_rect_inside(pixels, visual, raw, palette, 0, 320)) {
        return;
    }
    if ((chicago_rooftop_effects || flat_particle_gather || group == 10) && visual->additive) {
        ki_n64_flat_additive_rect_limit(pixels, visual, raw, palette, 0, 320, 240,
                                        group == 10 ? 16384 : 8192);
    } else {
        ki_hit_effect_draw_raw(pixels, visual, raw, palette);
    }
}

#define KI_HIT_FX_DRAW_TRANSIENT n64_draw_transient

static void draw_projected_particle_immediate(uint16_t *, const KiParticle *, unsigned,
                                              const int32_t[3]);
#include "impact_sparks.inc"

#define KI_HIT_FX_QUEUE_PARTICLE(pixels, particle, slot, point)                                    \
    (!shockwave_impacts && n64_queue_spark(pixels, particle, slot, point))
#define KI_HIT_FX_FLUSH_PARTICLES n64_flush_sparks

static KiEffectsState *n64_hit_effects_legacy_state(bool allocate) {
    static KiEffectsState *state;
    /* Normal matches already own a pool. Reserve a separate one only for
     * callers of the legacy hit effects API. */
    if (allocate && !state) {
        state = malloc(sizeof(*state));
        ki_assert(state, "Could not allocate legacy hit effect state");
        ki_effects_reset(state);
        ki_hit_effects_bytes += sizeof(*state);
    }
    return state;
}

#define KI_HIT_FX_LEGACY_STATE n64_hit_effects_legacy_state

#define KI_HIT_FX_END_PARTICLE_PASS() shockwave_particle_end()
