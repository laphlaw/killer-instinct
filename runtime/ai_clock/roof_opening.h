#pragma once
#include "planar_ready.h"
#include "runtime/projected_stage.h"
#include "roof_graph.h"
#include "roof_sprites.h"
#include "roof_projection.h"
#include "roof_advance.h"

typedef struct {
    KiPlanarReady plan;
    bool extra;
} KiRoofReadyPlan;

static bool roof_idle_plan(void *context, const KiCpuAiClock *clock, const KiGame *g,
                           const uint8_t trails[2]) {
    KiRoofReadyPlan *p = context;
    p->plan.epoch = clock->count_epoch;
    return !trails[0] && !trails[1] && !clock->return_cycles &&
           ki_spatial_idle_draws(&p->plan.draws, g, clock, p->extra);
}

/* Calibrated READY service windows. Reject a deadline that could straddle
 * either the last actor sample or the extra-update test. */
static inline bool roof_ready_gate(KiRoofTrial *out, unsigned stage, uint64_t actors,
                                   uint64_t scene, unsigned duration, unsigned hud) {
    KiArcadeAiFrame phase = out->next.phase;
    KiCpuAiTimerWindow timer = phase.timer;
    const unsigned period = 2 * 0xcb735u;
    uint64_t end = scene + duration, gate = end + 14 + hud;
    for (unsigned i = 0; timer.earliest + period <= gate + 320; i++) {
        uint64_t lo = timer.earliest + period, hi = timer.latest + period;
        if (i >= 2 || lo <= actors + 320 || hi + 320 >= gate) {
            return false;
        }
        unsigned cap = stage == KI1_STAGE_CHICAGO_ROOFTOP ? 112 : 64;
        if (lo > scene + 2000 && hi < scene + 900000) {
            cap = 32;
        } else if (hi < scene + 1020000) {
            cap = 40;
        } else if (lo > end - 150000) {
            cap = 48;
        }
        timer.earliest = lo + 30;
        timer.latest = hi + cap;
        timer.tick = (timer.tick + 1) % 60;
        out->work[out->services++] = timer;
        gate += 291 + 11 * (timer.tick == 59);
    }
    out->gate = gate;
    return ki_roof_gate(&out->next.boundary, phase.epoch, phase.frame, gate, phase.flip, timer);
}

static inline bool ki_roof_opening_trial(KiRoofTrial *out, const KiArcadeAi *ai, const KiGame *game,
                                         const KiCastleBanks *banks,
                                         const KiProjectedDrawAsset *mesh,
                                         const KiRoofOrder *draw_order, const KiRoofClock *clock,
                                         const KiTickInput *input) {
    if (!out || !ai || !game || !banks || !mesh || !mesh->source || !draw_order || !clock ||
        !input || clock == &out->next || draw_order == &out->draw_order || !banks->effects.data ||
        banks->effects.size < KI_FX_BYTES || clock->pass > input->tick ||
        input->tick != game->simulation.tick || input->tick >= KI_SESSION_CPU_START ||
        mesh->source->original_stage != game->simulation.stage) {
        return false;
    }
    out->update.ai = *ai;
    out->update.sound_count = 0;
    KiGame *after = &out->update.game;
    *after = *game;
    out->draw_order = *draw_order;
    out->next = *clock;
    out->services = 0;
    out->poll = 0;
    KiRoofClock *next = &out->next;
    KiRoofGate *boundary = &next->boundary;
    bool extra = boundary->extra != 0;
    if (extra && (boundary->frame != next->phase.frame || boundary->extra <= boundary->frame)) {
        return false;
    }
    next->pass += !extra;
    next->twice = extra;
    KiRoofReadyPlan p = {.extra = extra};
    KiArcadeAiTiming timing = {.frame = next->phase.frame,
                               .epoch = next->phase.epoch,
                               .entry = (extra ? boundary->extra - 20 : next->phase.frame) + 140 -
                                        (game->simulation.fighters[1].facing > 0),
                               .plan_actors = roof_idle_plan,
                               .sample = planar_ready_sample,
                               .context = &p,
                               .extra_update = extra,
                               .rooftop_pass = next->pass,
                               .double_step = clock->twice};
    if (!ki_arcade_ai_step_clocked(&out->update.ai, after, banks->effects.data, input,
                                   ki_arcade_ai_trial_sound, &out->update, &timing) ||
        out->update.sound_count > KI_AI_FRAME_SOUNDS || p.plan.cursor != p.plan.draws.count ||
        after->simulation.tick != input->tick + 1) {
        return false;
    }
    if (!extra) {
        const KiProjectedMotion *old = &game->simulation.projected_motion;
        KiRoofActiveWork w = {.camera = roof_camera_cycles(old, next->pass, clock->twice),
                              .fighters =
                                  roof_fighters(after, banks, game->effects.order[0], NULL)};
        if (!w.fighters ||
            !roof_display_work(w, &w, game, after, next->pass, clock->twice, banks, mesh,
                               &out->draw_order) ||
            w.display < 1500016 || w.display >= 2500016) {
            return false;
        }
        unsigned world = 4649;
        for (unsigned i = 0; i < KI_PARTICLES; i++) {
            world += 73 * (after->effects.particles[i].type != 0);
        }
        if (input->tick) {
            world += 8 * ((old->camera.value[4] > 102943) + (old->camera.value[5] > 205887));
        }
        uint64_t actors = next->phase.frame + p.plan.draws.actor_cycles;
        if (!roof_ready_gate(out, game->simulation.stage, actors, actors + world, w.display - 16,
                             w.hud)) {
            return false;
        }
        if (boundary->extra) {
            return true;
        }
    }
    if (!ki_roof_wait(&next->phase, &out->poll, boundary, p.plan.draws.extra_cycles)) {
        return false;
    }
    if (extra) {
        out->gate = out->poll;
    }
    *boundary = (KiRoofGate){0};
    return true;
}
