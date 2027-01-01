#pragma once
#include "castle_display.h"
#include "altar.h"

/* Opt-in active-frame provider for the planar Castle pair. The model
 * borrows the provider and the banks until solve_frame returns. Keep
 * each provider at a stable address for the duration of that call. */
typedef struct {
    KiCastleClock clock;
    KiCombatWorkHooks combat;
    KiActorWorkHooks actors;
    const KiCastleBanks *banks;
    unsigned render;
    const KiCpuAiTimerWindow *timer;
} KiCastleProvider;

static bool castle_begin(void *context, const KiCpuAiClock *engine, const KiGame *game,
                         const uint8_t trails[2]) {
    KiCastleProvider *provider = context;
    provider->clock = (KiCastleClock){.game = game, .trails = trails};
    provider->render = 0;
    return engine && trails && game;
}

static bool castle_measure(void *context, const KiCpuAiClock *engine, const KiGame *game,
                           KiArcadeAiSamples *samples) {
    KiCastleProvider *p = context;
    return p->clock.game == game && !p->clock.failed && !p->clock.pending_stun &&
           !p->clock.pending_jump && !p->clock.pending_hint && !p->clock.pending_reaction &&
           ki_castle_clock_measure(game, engine, &p->clock.work, samples, &p->render, p->timer);
}

static bool castle_finish(void *context, const KiGame *before, const KiGame *after,
                          KiArcadeAiProjection *projection, uint32_t *duration) {
    KiCastleProvider *p = context;
    return p->render && p->clock.game == after &&
           ki_castle_display_time(p->banks, &p->clock.work, before, after, p->render, duration) &&
           planar_particle_time(p->banks, after, projection, duration);
}

static inline bool clock_pair_model(KiCastleProvider *provider, const KiCastleBanks *banks,
                                    const KiGame *game, KiArcadeAiModel *model, unsigned *entry) {
    if (!provider || !banks || !game || !model || !entry || !clock_active_pair(game)) {
        return false;
    }
    /* 0854 uses the same planar distance routine as the gym. Only the
     * publication flag affects the 08A8 short path. */
    KiSimulation axes = game->simulation;
    axes.stage = KI1_STAGE_BOXING_GYM;
    bool published;
    if (!ki_simulation_axis_original_flat_published(&axes, &published)) {
        return false;
    }
    *entry = 139 + (axes.fighters[1].facing < 0) - 15 * !published;
    provider->banks = banks;
    provider->timer = NULL;
    provider->actors = ki_castle_actor_hooks(&provider->clock);
    provider->combat = ki_castle_combat_hooks(&provider->clock);
    *model = (KiArcadeAiModel){.context = provider,
                               .work = &provider->actors,
                               .combat = &provider->combat,
                               .begin = castle_begin,
                               .measure = castle_measure,
                               .finish = castle_finish,
                               .max_delay = 64};
    return true;
}

static inline bool ki_castle_clock_model(KiCastleProvider *provider, const KiCastleBanks *banks,
                                         const KiGame *game, KiArcadeAiModel *model,
                                         unsigned *entry) {
    return game && !clock_layered_stage(game->simulation.stage) &&
           clock_pair_model(provider, banks, game, model, entry);
}

/* Inside the planar decoder, service occurs at the first instruction
 * group boundary after Compare. This rounding is monotone, so both
 * ends of the incoming window suffice. Keep the full generic window
 * at transitions, including a possible second service in the wait. */
static inline void ki_castle_decode_timer(const KiCastleProvider *p, KiCpuAiTimerWindow *timer,
                                          KiCpuAiTimerWindow prior, KiArcadeAiTrial *trial) {
    uint64_t end = trial->engine.return_cycles + p->render;
    uint64_t scene = end - p->clock.work.background + 2;
    uint64_t lo = prior.earliest + 2 * 0xcb735u, hi = prior.latest + 2 * 0xcb735u;
    if (lo < scene || hi >= end || timer->tick != (prior.tick + 1) % 60 ||
        trial->next.gate_before != trial->next.gate_after) {
        return;
    }
    unsigned stage = KI1_STAGE_CASTLE_INTERIOR;
    unsigned view = trial->game.simulation.camera_x_q8 / ki_planar_motion[stage].divisor;
    unsigned lower = planar_decode_delay(view, lo - scene, stage, ki_castle_interior_tiles);
    unsigned upper = planar_decode_delay(view, hi - scene, stage, ki_castle_interior_tiles);
    if (lower && upper && lo + lower >= timer->earliest && hi + upper <= timer->latest &&
        lo + lower <= hi + upper) {
        timer->earliest = lo + lower;
        timer->latest = hi + upper;
        trial->next.timer = *timer;
    }
}
