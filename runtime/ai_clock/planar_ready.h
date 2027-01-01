#pragma once
#include "castle_ready.h"
#include "idle.h"
#include "altar_active.h"

/* Stationary openings only. Mountain Temple admits Glacius frost. */
typedef struct {
    KiIdleDraws draws;
    unsigned cursor, work_delay;
    KiCpuAiTimerWindow service;
    uint64_t epoch;
} KiPlanarReady;

static bool planar_ready_plan(void *context, const KiCpuAiClock *engine, const KiGame *game,
                              const uint8_t trails[2]) {
    KiPlanarReady *plan = context;
    plan->epoch = engine->count_epoch;
    if (trails[0] || trails[1] || engine->return_cycles) {
        return false;
    }
    if (game->simulation.stage == KI1_STAGE_CANYON ||
        game->simulation.stage == KI1_STAGE_COLISEUM) {
        return ki_spatial_idle_draws(&plan->draws, game, engine, false);
    }
    return ki_direct_idle_draws(&plan->draws, game, engine);
}

static uint64_t planar_ready_sample(void *context, const KiCpuAiClock *engine, bool damage,
                                    unsigned victim, unsigned range) {
    (void)victim;
    (void)range;
    KiPlanarReady *plan = context;
    if (damage || plan->epoch != engine->count_epoch || plan->cursor >= plan->draws.count) {
        return 0;
    }
    return plan->draws.cycles[plan->cursor++];
}

static inline bool ready_window(KiCpuAiFrameWindow *next, const KiArcadeAiFrame *phase,
                                unsigned tick, uint64_t actors, uint64_t display_end, uint64_t gate,
                                unsigned delay) {
    /* A partial first interval can cross the video edge during drawing.
     * At 1418 the first Cause read then succeeds. Do not extend this
     * shortcut across a timer service or an extra simulation pass. */
    const unsigned video = 1695456;
    uint64_t edge = phase->frame + video - phase->frame % video;
    if (!tick && edge + 320 < gate && actors < edge && phase->epoch <= phase->timer.earliest &&
        phase->timer.earliest == phase->timer.latest && phase->timer.latest <= phase->frame &&
        phase->timer.tick < 60 && phase->timer.earliest + 2 * 0xcb735u > gate + 320 &&
        gate - phase->frame < 2 * 0xcf000u - 1) {
        *next = (KiCpuAiFrameWindow){
            .gate = gate, .frame = gate + 29, .timer = phase->timer, .flip = phase->flip ^ 1};
        return true;
    }
    if (!ki_cpu_ai_frame_window_bounded(next, phase->epoch, phase->frame, actors, gate, phase->flip,
                                        phase->timer, delay)) {
        return false;
    }
    /* The READY voice masks interrupts from 03E54 through 03F58.
     * The pending Compare fires on re-enable. The sample lies twelve
     * foreground cycles before C448, which follows 10536 cycles after
     * the world display. Reject uncertain boundaries. */
    if (tick == 31 && next->service_in_work) {
        uint64_t lo = phase->timer.earliest + 2 * 0xcb735u;
        uint64_t hi = phase->timer.latest + 2 * 0xcb735u;
        if (lo > display_end + 320 && hi < display_end + 10200) {
            if (next->service_in_wait) {
                return false;
            }
            next->timer.earliest = next->timer.latest = display_end + 10524;
        } else if (hi >= display_end && lo <= display_end + 10536) {
            return false;
        }
    }
    return true;
}

/* Use a disposable game and driver. Publish only after the frame and
 * timer endpoints agree. */
static inline bool ready_step(KiArcadeAi *ai, KiGame *game, const KiTickInput *input,
                              const KiCastleBanks *banks, const KiArcadeAiFrame *phase,
                              KiPlanarReady *plan, KiCpuAiFrameWindow *next, bool layered,
                              KiSoundSink sound, void *context) {
    if (!ai || !game || !input || !phase || !plan || !next || !banks || !banks->effects.data ||
        banks->effects.size < KI_FX_BYTES || !banks->hud.data || banks->hud.size < KI_HUD_BYTES ||
        !banks->combo.data || banks->combo.size < KI_COMBO_BYTES ||
        phase->frame > UINT64_MAX - 4 * 1695456u || phase->frame < phase->epoch ||
        input->tick != game->simulation.tick || input->tick >= KI_SESSION_CPU_START ||
        phase->flip > 1 || !ai->arcade_profile || ai->attract_profile ||
        game->simulation.shake_active) {
        return false;
    }
    unsigned stage = game->simulation.stage;
    if (layered != (stage == KI1_STAGE_CANYON || stage == KI1_STAGE_COLISEUM)) {
        return false;
    }
    *plan = (KiPlanarReady){0};
    KiArcadeAiTiming timing = {.frame = phase->frame,
                               .epoch = phase->epoch,
                               .entry = phase->frame + 140,
                               .plan_actors = planar_ready_plan,
                               .sample = planar_ready_sample,
                               .context = plan};
    if (!ki_arcade_ai_step_clocked(ai, game, banks->effects.data, input, sound, context, &timing) ||
        plan->cursor != plan->draws.count || !plan->draws.actor_cycles ||
        game->simulation.tick != input->tick + 1) {
        return false;
    }
    return true;
}

/* Use a disposable game and driver. Publish only after the frame and
 * timer endpoints agree. The initial state is produced by ki_direct_select. */
static inline bool ki_planar_ready_trial(KiArcadeAi *ai, KiGame *game, const KiTickInput *input,
                                         const KiCastleBanks *banks, const KiArcadeAiFrame *phase,
                                         KiPlanarReady *plan, KiCpuAiFrameWindow *next,
                                         KiSoundSink sound, void *context) {
    if (!game) {
        return false;
    }
    unsigned last_round = game->combat.round_ticks, last_clock = game->match_clock;
    if (!ready_step(ai, game, input, banks, phase, plan, next, false, sound, context)) {
        return false;
    }
    unsigned frost = 0;
    for (unsigned i = 2; i < 32; i++) {
        if (game->effects.actors[i].type == 22 &&
            game->simulation.stage == KI1_STAGE_MOUNTAIN_TEMPLE) {
            ++frost;
        } else if (game->effects.actors[i].type) {
            return false;
        }
    }
    /* Fixed 12DC camera decode, display setup relative to Castle and
     * 1460 profile drawing. Only the stationary opening is measured. */
    unsigned decode;
    KiPlanarDisplay layout = planar_display_profile(game->simulation.stage);
    if (!layout.labels) {
        return false;
    }
    unsigned delay = 64;
    switch (game->simulation.stage) {
    case KI1_STAGE_MOUNTAIN_TEMPLE: {
        uint64_t lo = phase->timer.earliest + 2 * 0xcb735u;
        uint64_t hi = phase->timer.latest + 2 * 0xcb735u;
        uint64_t start = phase->frame + plan->draws.actor_cycles + 3935 + 92 * frost;
        /* 30C30 loads two strips, then 30C38 walks forty tiles.
         * The odd displacement path costs 112 additional cycles.
         * Only narrow the measured delay if the entire deadline
         * range lies in a single pass. */
        decode = 169;
        for (unsigned i = 0; i < 30; ++i) {
            unsigned strips = 4605 + (i == 0 ? 32 : 0);
            unsigned tiles = (i == 29 ? 2796 : 2805) + 112 * ki_castle_temple_rows[i];
            if (lo >= start + decode && hi + 32 < start + decode + strips) {
                delay = 32;
            }
            decode += strips;
            if (lo >= start + decode && hi + 40 < start + decode + tiles) {
                delay = 40;
            }
            decode += tiles;
        }
        decode += 22;
        break;
    }
    case KI1_STAGE_TIGER_SHRINE:
        decode = 290421;
        break;
    case KI1_STAGE_ALTAR:
        decode = 221318;
        break;
    case KI1_STAGE_LAVA_BRIDGE:
        decode = 309413;
        break;
    case KI1_STAGE_INDUSTRIAL_WAREHOUSE:
        decode = 244805;
        break;
    default:
        return false;
    }
    KiClockWork work = {0};
    KiCastleDisplay display = {.banks = banks, .work = &work, .reflected = layout.reflected};
    planar_display_work(&display, game);
    castle_hud_pass(&display, game, input->tick, last_round, 0, last_clock);
    if (display.failed || work.display > 1695456 || work.hud > 1695456) {
        return false;
    }
    uint64_t actors = phase->frame + plan->draws.actor_cycles;
    /* 09A4..1300 outside 12DC costs 3946. Replace the Castle HUD
     * nameplate contribution with the selected pair's measured cost. */
    uint64_t display_end = actors + 3946 + decode + work.display + layout.setup + 92 * frost;
    uint64_t gate = display_end + work.hud + 1477 + layout.labels - 14526;
    if (frost) {
        uint64_t due = phase->timer.earliest + 2 * 0xcb735u;
        if (due > display_end) {
            delay = 37;
        } else if (due > display_end - work.display) {
            delay = 40;
        }
    }
    plan->work_delay = delay;
    if (!ready_window(next, phase, input->tick, actors, display_end, gate, delay)) {
        return false;
    }
    /* The masked voice at age 31 supplies the last exact timer anchor. */
    if (game->simulation.stage == KI1_STAGE_ALTAR && input->tick > 31) {
        KiAltarDisplay span = {actors + 3935, actors + 3946 + decode, display_end};
        return altar_refine(&next->timer, &plan->service, game, banks, phase, next->gate, span);
    }
    return true;
}
