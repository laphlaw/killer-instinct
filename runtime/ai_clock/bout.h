#pragma once
#include "layered_active.h"
#include "roof_opening.h"

/* One first-bout clock. The initial phase is supplied separately by
 * selection. Only projected stages retain a pending second update. */
typedef struct {
    KiRoofClock time;
    KiRoofOrder draw_order;
    unsigned stage, cpu, tick;
} KiBoutClock;

/* A layout needs only one update buffer. Scratch is never part of a
 * checkpoint. The caller owns all immutable banks and draw assets. */
typedef union {
    KiRoofTrial roof;

    struct {
        KiArcadeAiTrial update;
        KiLayeredProvider layers;
        uint64_t ready_gate;
    } flat;
} KiBoutScratch;

static inline bool ki_bout_projected(unsigned stage) {
    return stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
           stage == KI1_STAGE_DESERT_ROOFTOP;
}

static inline bool ki_bout_clock_start(KiBoutClock *clock, KiGame *game,
                                       const KiArcadeAiFrame *phase,
                                       const KiProjectedDrawAsset *mesh) {
    if (!clock || !game || !ki_arcade_ai_valid_phase(phase) || game->simulation.tick ||
        game->combat.cpu_mask != 2 ||
        game->simulation.fighters[0].character != KI_CHARACTER_COMBO) {
        return false;
    }
    unsigned stage = game->simulation.stage, cpu = game->simulation.fighters[1].character;
    if (ki_bout_projected(stage)) {
        KiRoofOrder order;
        /* The host can pre-render the camera. READY must own its first update. */
        if (!mesh || !mesh->source || mesh->source->original_stage != stage ||
            !ki_roof_order_init(&order, mesh)) {
            return false;
        }
        bool ok = stage == KI1_STAGE_CASTLE_ROOFTOP
                      ? cpu == KI_CHARACTER_SPINAL &&
                            ki_projected_scene6_boot(&game->projected_scene6, mesh->source)
                  : stage == KI1_STAGE_CHICAGO_ROOFTOP
                      ? cpu == KI_CHARACTER_ORCHID &&
                            ki_projected_scene7_boot(&game->projected_scene7, mesh->source)
                      : cpu == KI_CHARACTER_CINDER &&
                            ki_projected_scene8_boot(&game->projected_scene8, mesh->source);
        if (!ok) {
            return false;
        }
        clock->draw_order = order;
    } else if (!clock_active_pair(game)) {
        return false;
    }
    clock->tick = 0;
    clock->stage = stage;
    clock->cpu = cpu;
    clock->time = (KiRoofClock){.phase = *phase, .origin = phase->timer.latest};
    game->hud.players[0].display_q8 = 0;
    game->hud.players[1].display_q8 = 0;
    return true;
}

static inline bool bout_flat_trial(KiBoutScratch *scratch, KiArcadeAiFrame *phase,
                                   const KiArcadeAi *driver, const KiGame *game,
                                   const KiTickInput *record, const KiCastleBanks *banks,
                                   const KiLayeredAsset *asset) {
    unsigned stage = game->simulation.stage;
    bool layered = clock_layered_stage(stage);
    KiArcadeAiTrial *trial = &scratch->flat.update;
    if (record->tick < KI_SESSION_CPU_START) {
        KiCastleReady ready;
        KiPlanarReady planar;
        KiCpuAiFrameWindow next;
        trial->sound_count = 0;
        trial->ai = *driver;
        ki_arcade_ai_copy_flat(&trial->game, game);
        bool ok;
        if (stage == KI1_STAGE_CASTLE_INTERIOR) {
            ok = ki_castle_ready_trial(&trial->ai, &trial->game, record, ki_arcade_ai_trial_sound,
                                       trial, banks, game, phase, &ready, &next);
        } else if (layered) {
            ok = ki_layered_ready_trial(&trial->ai, &trial->game, record, banks, asset, phase,
                                        &planar, &next, ki_arcade_ai_trial_sound, trial);
        } else {
            ok = ki_planar_ready_trial(&trial->ai, &trial->game, record, banks, phase, &planar,
                                       &next, ki_arcade_ai_trial_sound, trial);
        }
        if (!ok) {
            return false;
        }
        phase->frame = next.frame;
        phase->timer = next.timer;
        phase->flip = next.flip;
        scratch->flat.ready_gate = next.gate;
        return true;
    }
    KiCastleProvider *provider = &scratch->flat.layers.base;
    if (stage == KI1_STAGE_ALTAR) {
        KiCpuAiTimerWindow work;
        if (!ki_altar_trial(trial, &work, provider, driver, game, banks, record, phase)) {
            return false;
        }
        phase->frame = trial->next.frame;
        phase->timer = trial->next.timer;
        phase->flip = trial->next.flip;
        return true;
    }
    KiArcadeAiModel model;
    unsigned entry;
    bool ok =
        layered ? ki_layered_clock_model(&scratch->flat.layers, banks, asset, game, &model, &entry)
                : ki_castle_clock_model(provider, banks, game, &model, &entry);
    if (!ok) {
        return false;
    }
    KiCpuAiTimerWindow prior = phase->timer;
    if (stage == KI1_STAGE_CASTLE_INTERIOR) {
        provider->timer = &prior;
    }
    if (!ki_arcade_ai_plan_flat_frame(driver, game, banks->effects.data, record, phase, entry,
                                      &model, trial)) {
        return false;
    }
    if (stage == KI1_STAGE_CASTLE_INTERIOR) {
        ki_castle_decode_timer(provider, &phase->timer, prior, trial);
    }
    return true;
}

/* Reject unsupported inputs without advancing the live clock, game
 * or sound queue. A successful callback sees the new clock and game. */
static inline bool ki_bout_clock_step(KiBoutClock *clock, KiBoutScratch *scratch,
                                      KiArcadeAi *driver, KiGame *game, const KiTickInput *record,
                                      const KiCastleBanks *banks, const KiLayeredAsset *asset,
                                      const KiProjectedDrawAsset *mesh, KiSoundSink sound,
                                      void *context) {
    if (!clock || !scratch || !driver || !game || !record || !banks || !banks->effects.data ||
        banks->effects.size < KI_FX_BYTES || !driver->arcade_profile || driver->attract_profile ||
        game->combat.cpu_mask != 2 || game->simulation.stage != clock->stage ||
        game->simulation.fighters[0].character != KI_CHARACTER_COMBO ||
        game->simulation.fighters[1].character != clock->cpu || record->tick != clock->tick ||
        record->tick != game->simulation.tick || record->tick != driver->frame_clock) {
        return false;
    }
    if ((clock->stage == KI1_STAGE_CASTLE_INTERIOR || clock->stage == KI1_STAGE_ALTAR) &&
        (!banks->motion || banks->motion_count != 99 || banks->motion_stage != clock->stage)) {
        return false;
    }
    if (clock->stage == KI1_STAGE_CASTLE_INTERIOR && !banks->castle_runs) {
        return false;
    }
    bool fight = record->tick >= KI_SESSION_CPU_START;
    bool projected = ki_bout_projected(clock->stage);
    KiArcadeAiTrial *trial;
    KiArcadeAiFrame phase = clock->time.phase;
    if (projected) {
        KiRoofTrial *step = &scratch->roof;
        if (!mesh || !mesh->source || mesh->source->original_stage != clock->stage ||
            !(fight ? ki_roof_advance : ki_roof_opening_trial)(
                step, driver, game, banks, mesh, &clock->draw_order, &clock->time, record)) {
            return false;
        }
        trial = &step->update;
    } else {
        if (!bout_flat_trial(scratch, &phase, driver, game, record, banks, asset)) {
            return false;
        }
        trial = &scratch->flat.update;
    }
    if (trial->sound_count > KI_AI_FRAME_SOUNDS ||
        trial->game.simulation.tick != record->tick + 1 ||
        trial->ai.frame_clock != driver->frame_clock + 1) {
        return false;
    }
    if (!projected &&
        (clock->stage == KI1_STAGE_SKY_PLATFORM || trial->game.simulation.stage != clock->stage)) {
        return false;
    }
    if (projected) {
        clock->time = scratch->roof.next;
        clock->draw_order = scratch->roof.draw_order;
    } else {
        clock->time.phase = phase;
    }
    ++clock->tick;
    if (!projected) {
        return ki_arcade_ai_publish_flat(driver, game, record, sound, context, trial);
    }
    if (!fight) {
        return ki_arcade_ai_publish_ready(driver, game, sound, context, trial);
    }
    ki_arcade_ai_publish_update(driver, game, record, sound, context, trial);
    return true;
}
