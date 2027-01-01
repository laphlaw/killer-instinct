/* The shared effect pool, its data bank and palettes, and the frame drawing
 * declared in hit_effects.h. A platform can replace parts of the drawing
 * through the KI_HIT_FX_ hooks in hit_effects_policy.h. */

#include "core/effects/hit_effects.h"
#include "core/generated/hit_effects_data.h"
#ifndef KI_SURFACE_BGR
#define KI_SURFACE_BGR(s) 0
#define KI_SURFACE_SET_BGR(s, v) ((void)0)
#endif
static unsigned surface_bgr;
#ifndef KI_SURFACE_X_OFFSET
#define KI_SURFACE_X_OFFSET(s) 0
#endif
static int surface_x_offset;
static KiSurface *projection_surface;
#define KI_FX_BGR_SURFACE surface_bgr
#include "core/effects/hit_effects_render.h"
#include "core/render/fighters.h"
#include "core/render_effect_policy.h"
#include "core/combat/combat.h"
#include <limits.h>
#include <string.h>

static uint16_t blood_palette[2][128], flash_palette[14][32], particle_palette[14][48];
static void particle_project(const KiSimulation *, int32_t, int32_t, int32_t, int32_t[3]);
#include "core/effects/hit_effects_policy.h"
#ifndef KI_HIT_FX_PARTICLES
#define KI_HIT_FX_PARTICLES(call) call
#endif
#ifndef KI_HIT_FX_END_PARTICLE_PASS
#define KI_HIT_FX_END_PARTICLE_PASS() ((void)0)
#endif
#ifndef KI_HIT_FX_DRAW_STAGE
#define KI_HIT_FX_DRAW_STAGE(simulation, state) ((void)0)
#endif
#ifndef KI_HIT_FX_OMITTED_SHADOWS
#define KI_HIT_FX_OMITTED_SHADOWS(state) 0u
#endif
#ifndef KI_HIT_FX_PARTICLE_PROJECT
#define KI_HIT_FX_PARTICLE_PROJECT particle_project
#endif
#ifndef KI_HIT_FX_SKIP_PARTICLE_PROJECTION
#define KI_HIT_FX_SKIP_PARTICLE_PROJECTION(type, slot) false
#endif
#ifndef KI_HIT_FX_PREPARE_IMPACT
#define KI_HIT_FX_PREPARE_IMPACT(raw) ((void)sizeof(raw))
#define KI_HIT_FX_DRAW_PARTICLE(type, pixels, visual, raw, palette)                                \
    ki_hit_effect_draw_raw(pixels, visual, raw, palette)
#define KI_HIT_FX_PARTICLE_VISIBLE(type, slot) true
#define KI_HIT_FX_ACTOR_VISIBLE(type, slot) true
#endif
#ifndef KI_HIT_FX_DRAW_TRANSIENT
#define KI_HIT_FX_DRAW_TRANSIENT(pixels, visual, raw, palette, group)                              \
    ki_hit_effect_draw_raw(pixels, visual, raw, palette)
#endif
#ifndef KI_HIT_FX_QUEUE_PARTICLE
#define KI_HIT_FX_QUEUE_PARTICLE(pixels, particle, slot, point) false
#define KI_HIT_FX_FLUSH_PARTICLES(pixels) ((void)0)
#endif
#ifndef KI_HIT_FX_LEGACY_STATE
static KiEffectsState legacy_effects;

static KiEffectsState *legacy_state(bool allocate) {
    (void)allocate;
    return &legacy_effects;
}

#define KI_HIT_FX_LEGACY_STATE legacy_state
#endif
unsigned ki_hit_effects_bytes, ki_hit_effects_load_us, ki_hit_effects_draw_us;
unsigned ki_hit_effects_active, ki_hit_effects_peak, ki_hit_effects_errors;
static uint8_t *bank;

static unsigned render_le32(const uint8_t *p) {
    return p[0] | (unsigned)p[1] << 8 | (unsigned)p[2] << 16 | (unsigned)p[3] << 24;
}

static int32_t effect_draw_scale(int32_t scale, uint16_t stretch) {
    if (scale <= 0) {
        return 0;
    }
    if (!stretch) {
        return scale;
    }
    /* Near the camera plane, a projected transient can exceed the signed
     * fixed-point multiply. A wrapped scale is not a drawable sprite. */
    int64_t product = (int64_t)scale * stretch;
    return product <= INT32_MAX ? (int32_t)(product >> 12) : 0;
}

static void particle_project(const KiSimulation *s, int32_t x, int32_t y, int32_t z,
                             int32_t out[3]) {
#ifdef KI_SURFACE_PROJECT_POINT
    if (projection_surface && KI_SURFACE_PROJECT_POINT(projection_surface, x, y, z, out)) {
        return;
    }
#endif
    ki_effects_project_point(s, x, y, z, out);
}

const uint8_t *ki_hit_effects_bank(void) {
    return bank;
}

static void publish(const KiEffectsState *state) {
    ki_hit_effects_active = state ? state->active : 0;
    ki_hit_effects_peak = state ? state->peak : 0;
    ki_hit_effects_errors = state ? state->errors : 0;
}

void ki_hit_effects_reset(void) {
    KiEffectsState *state = KI_HIT_FX_LEGACY_STATE(false);
    if (state) {
        ki_effects_reset(state);
    }
    publish(state);
}

void ki_hit_effects_begin_tick(const KiSimulation *s) {
    ki_effects_begin_tick(KI_HIT_FX_LEGACY_STATE(true), s);
}

void ki_hit_effects_order(unsigned a, unsigned p) {
    KiEffectsState *state = KI_HIT_FX_LEGACY_STATE(true);
    ki_effects_order(state, a, p);
    publish(state);
}

void ki_hit_effects_spawn(const KiSimulation *s, unsigned a, unsigned v, const uint8_t r[32],
                          bool blocked) {
    KiEffectsState *state = KI_HIT_FX_LEGACY_STATE(true);
    ki_effects_spawn(state, bank, s, a, v, ki_vitals[v].chain_hits + 1, r, blocked);
    publish(state);
}

void ki_hit_effects_tick(KiSimulation *s) {
    KiEffectsState *state = KI_HIT_FX_LEGACY_STATE(true);
    ki_effects_tick(state, bank, s);
    publish(state);
}

void ki_hit_effects_project(const KiSimulation *s) {
    ki_effects_project(KI_HIT_FX_LEGACY_STATE(true), s);
}

static void load_palettes(void) {
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < 128; ++i) {
            blood_palette[p][i] = ki_fx_le16(bank + KI_FX_BLOOD_PALETTES + p * 256 + i * 2);
        }
    }
    for (unsigned p = 0; p < 14; ++p) {
        for (unsigned i = 0; i < 32; ++i) {
            flash_palette[p][i] = ki_fx_le16(bank + KI_FX_FLASH_PALETTES + p * 64 + i * 2);
        }
    }
    for (unsigned p = 0; p < 14; ++p) {
        for (unsigned i = 0; i < 48; ++i) {
            particle_palette[p][i] = ki_fx_le16(bank + KI_FX_PARTICLE_PALETTES + p * 96 + i * 2);
        }
    }
}

void ki_hit_effects_init(void) {
    uint64_t t = ki_ticks();
    int size = 0;
    bank = ki_asset_load("/hit-effects.bin", &size);
    ki_assert(bank && size == KI_FX_BYTES, "Transient effects bank missing");
    load_palettes();
    const uint8_t *impact_group = bank + KI_FX_GROUP_6;
    KI_HIT_FX_PREPARE_IMPACT(impact_group + render_le32(impact_group + 8));
    size_t legacy_bytes = KI_HIT_FX_LEGACY_STATE(false) ? sizeof(KiEffectsState) : 0;
    ki_hit_effects_bytes = size + legacy_bytes + sizeof(blood_palette) + sizeof(flash_palette) +
                           sizeof(particle_palette);
    ki_hit_effects_load_us = ki_ticks_to_us(ki_ticks() - t);
    ki_hit_effects_reset();
}

/* 02424: small particles straddle the body painter pass by projected depth.
 * The palette window includes the preceding entries used by the fade pointer. */
static void draw_particle(uint16_t *pixels, const KiParticle *particle, const int32_t point[3]) {
    int scale = point[2] >> 9;
    const uint8_t *group;
    unsigned frame;
    const uint16_t *palette;
    if (particle->type == 2) {
        /* 0251c–02534: animated group200, four ticks per frame, no type1 fade. */
        group = bank + KI_FX_GROUP_200;
        frame = (particle->phase >> 2) + 1;
        palette = flash_palette[particle->color % 14];
    } else {
        group = bank + KI_FX_GROUP_6;
        frame = 1;
        if (particle->life < 8) {
            scale = (scale * particle->life) >> 3;
        }
        palette = particle_palette[particle->color % 14] + 16 -
                  (particle->life < 16 ? 15 - particle->life : 0);
    }
    if (scale > 1 && frame <= group[2]) {
        const uint8_t *raw = group + render_le32(group + 4 + frame * 4);
        KiHitEffectVisual visual = {point[0], point[1], scale >> 1, scale >> 1, 1, 1};
        KI_HIT_FX_DRAW_PARTICLE(particle->type, pixels, &visual, raw, palette);
    }
}

static void draw_projected_particle_immediate(uint16_t *pixels, const KiParticle *particle,
                                              unsigned slot, const int32_t point[3]) {
    (void)slot;
    if (!KI_HIT_FX_PARTICLE_VISIBLE(particle->type, slot)) {
        return;
    }
    if (particle->type == 3) {
        KiSurface frame = {.buffer = pixels};
        KI_SURFACE_SET_BGR(&frame, surface_bgr);
        ki_fighters_draw_resource(&frame, particle, point);
    } else {
        uint64_t start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_PARTICLE, particle->type);
        draw_particle(pixels, particle, point);
        KI_RENDER_FX_END(KI_RENDER_FX_PARTICLE, particle->type, start);
    }
}

static void draw_projected_particle(uint16_t *pixels, const KiParticle *particle, unsigned slot,
                                    const int32_t point[3]) {
    if (!KI_HIT_FX_QUEUE_PARTICLE(pixels, particle, slot, point)) {
        draw_projected_particle_immediate(pixels, particle, slot, point);
    }
}

#if defined(KI_HIT_FX_REUSE_PARTICLE_PROJECTIONS) && !defined(KI_SURFACE_PROJECT_POINT)
#define KI_CACHE_FRONT_PARTICLES 1

typedef struct {
    unsigned slot;
    int32_t point[3];
} KiFrontParticle;

static KiFrontParticle front_particles[KI_PARTICLES];
static unsigned front_count;
#else
#define KI_CACHE_FRONT_PARTICLES 0
#endif

static void draw_particles(uint16_t *pixels, const KiSimulation *simulation,
                           const KiEffectsState *state, bool front) {
#if KI_CACHE_FRONT_PARTICLES
    /* The rear pass already projects every active slot. Save only front
     * particles and preserve ascending slot order on both sides of the actors. */
    if (front) {
        for (unsigned i = 0; i < front_count; ++i) {
            const KiFrontParticle *saved = &front_particles[i];
            draw_projected_particle(pixels, &state->particles[saved->slot], saved->slot,
                                    saved->point);
        }
        KI_HIT_FX_FLUSH_PARTICLES(pixels);
        return;
    }
    front_count = 0;
#endif
    int32_t left[3], right[3];
    KI_HIT_FX_PARTICLE_PROJECT(simulation, simulation->fighters[0].x_q8,
                               simulation->fighters[0].elevation_q8, 68608, left);
    KI_HIT_FX_PARTICLE_PROJECT(simulation, simulation->fighters[1].x_q8,
                               simulation->fighters[1].elevation_q8, 68608, right);
    int32_t split = ((left[2] >> 9) + (right[2] >> 9)) * 256;
    for (unsigned i = 0; i < KI_PARTICLES; ++i) {
        const KiParticle *particle = &state->particles[i];
        if (particle->type != 1 && particle->type != 2 && particle->type != 3) {
            continue;
        }
        if (!KI_RENDER_FX_ALLOW(particle->type == 3 ? KI_RENDER_FX_RESOURCE
                                                    : KI_RENDER_FX_PARTICLE)) {
            continue;
        }
        if (KI_HIT_FX_SKIP_PARTICLE_PROJECTION(particle->type, i)) {
            continue;
        }
        int32_t point[3];
        KI_HIT_FX_PARTICLE_PROJECT(simulation, particle->x, particle->y, particle->z, point);
        point[0] += surface_x_offset * 65536;
#if KI_CACHE_FRONT_PARTICLES
        if (point[2] >= split) {
            front_particles[front_count++] = (KiFrontParticle){i, {point[0], point[1], point[2]}};
            continue;
        }
#else
        if ((point[2] >= split) != front) {
            continue;
        }
#endif
        draw_projected_particle(pixels, particle, i, point);
    }
    KI_HIT_FX_FLUSH_PARTICLES(pixels);
}

static void draw_particle_pass(uint16_t *pixels, const KiSimulation *simulation,
                               const KiEffectsState *state, bool front) {
    draw_particles(pixels, simulation, state, front);
    KI_HIT_FX_END_PARTICLE_PASS();
}

void ki_hit_effects_draw_state(KiSurface *frame, const KiSimulation *s,
                               const KiEffectsState *state) {
    surface_bgr = KI_SURFACE_BGR(frame);
    surface_x_offset = KI_SURFACE_X_OFFSET(frame);
    projection_surface = frame;
    ki_fighters_draw_begin(frame, s);
    uint16_t *pixels = ki_cpu_address(frame->buffer);
    ki_hit_effects_draw_us = 0;
    KI_HIT_FX_DRAW_STAGE(s, state);
    KI_HIT_FX_PARTICLES(draw_particle_pass(pixels, s, state, false));
    const unsigned omitted = KI_HIT_FX_OMITTED_SHADOWS(state);
    for (int j = 31; j >= 0; --j) {
        unsigned i = state->order[j];
        if (i < 2) {
            ki_fighters_draw_player(frame, s, i);
            continue;
        }
        const KiEffect *e = &state->actors[i];
        if (e->type == 18 || e->type == 30 || e->type == 31 || e->type == 32 || e->type == 22) {
            if (!(omitted & (1u << i))) {
                ki_fighters_draw_projectile(frame, e);
            }
            continue;
        }
        /* 16D0 draws frame one for blood allocated into an already
         * visited slot. Its script counter stays zero until the next update. */
        unsigned image = e->type == 17 && !e->frame ? 1 : e->frame;
        if ((e->type != 17 && e->type != 21 && e->type != 26 && e->type != 29) || !image) {
            continue;
        }
        uint64_t extra_start = KI_RENDER_FX_BEGIN(KI_RENDER_FX_TRANSIENT, e->type == 17   ? 0
                                                                          : e->type == 21 ? 1
                                                                                          : 2);
        uint64_t t = ki_ticks();
        const KiEffectGroup *g = NULL;
        for (unsigned n = 0; n < sizeof(ki_effect_groups) / sizeof(*ki_effect_groups); ++n) {
            if (ki_effect_groups[n].group == e->group) {
                g = &ki_effect_groups[n];
            }
        }
        const uint8_t *base = bank;
        KiEffectGroup embedded;
        if (e->type == 17 && e->group == 57) {
            base = ki_blood_group_57;
            embedded = (KiEffectGroup){57, 0, sizeof ki_blood_group_57, base[2]};
            g = &embedded;
        } else if (e->type == 29 && e->group == 62) {
            base = ki_sabrewulf_trail_group;
            embedded = (KiEffectGroup){62, 0, sizeof ki_sabrewulf_trail_group, base[2]};
            g = &embedded;
        }
        if (!g || image > g->frames) {
            ++ki_hit_effects_errors;
            continue;
        }
        const uint8_t *raw = base + g->offset;
        unsigned offset = render_le32(raw + 4 + image * 4);
        if (offset >= g->bytes) {
            continue;
        }
        int32_t sx = effect_draw_scale(e->scale, e->stretch_x),
                sy = effect_draw_scale(e->scale, e->stretch_y);
        if (!sx || !sy) {
            KI_RENDER_FX_END(KI_RENDER_FX_TRANSIENT,
                             e->type == 17   ? 0
                             : e->type == 21 ? 1
                                             : 2,
                             extra_start);
            continue;
        }
        KiHitEffectVisual v = {e->sx, e->sy, sx, sy, e->facing, e->type == 21 || e->type == 26};
        const uint16_t *pal = (e->type == 21 || e->type == 26) ? flash_palette[e->palette % 14]
                                                               : blood_palette[e->palette == 69];
        if (e->type == 29) {
            pal = ki_sabrewulf_trail_palette;
        }
        if (e->type == 17 && e->palette == 72 && e->victim < 2 &&
            s->fighters[e->victim].character == KI_CHARACTER_RIPTOR) {
            pal = ki_riptor_blood_palette;
        }
        if (!KI_HIT_FX_ACTOR_VISIBLE(e->type, i)) {
            KI_RENDER_FX_END(KI_RENDER_FX_TRANSIENT, 0, extra_start);
            continue;
        }
        KI_HIT_FX_DRAW_TRANSIENT(pixels, &v, raw + offset, pal, g->group);
        ki_hit_effects_draw_us += ki_ticks_to_us(ki_ticks() - t);
        KI_RENDER_FX_END(KI_RENDER_FX_TRANSIENT,
                         e->type == 17   ? 0
                         : e->type == 21 ? 1
                                         : 2,
                         extra_start);
    }
    KI_HIT_FX_PARTICLES(draw_particle_pass(pixels, s, state, true));
    ki_fighters_draw_end(frame);
    projection_surface = NULL;
}

void ki_hit_effects_draw(KiSurface *f, const KiSimulation *s) {
    ki_hit_effects_draw_state(f, s, KI_HIT_FX_LEGACY_STATE(true));
}
