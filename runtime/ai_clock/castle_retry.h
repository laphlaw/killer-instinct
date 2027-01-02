#pragma once
#include "selection_clock.h"

typedef struct {
    uint64_t result, disk;
    KiCpuAiTimerWindow timer;
    unsigned cylinder;
} KiCastleExit;

/* The ordinary loss exits at 21DC after the final actor, before the
 * world, contact and background passes. Keep the pre-update Compare
 * window. The usual end-of-frame wait never runs on this path. */
static inline bool ki_castle_exit(KiCastleExit *out, const KiGame *game, const KiCastleProvider *p,
                                  const KiArcadeAiTrial *trial, KiCpuAiTimerWindow timer) {
    const KiClockWork *w = &p->clock.work;
    const KiCinematicState *v = &game->combat.finishing.cinematic[1];
    unsigned tail = w->world + 205 + w->background;
    if (game->simulation.stage != KI1_STAGE_CASTLE_INTERIOR ||
        game->simulation.fighters[1].character != KI_CHARACTER_SABREWULF ||
        game->combat.result_mode != KI_RESULT_ORDINARY || game->combat.finishing.result_owner != 8 ||
        game->combat.finishing.result_ticks != 60 || v->remaining || !v->sector || v->index ||
        (v->rate != 30 && v->rate != 60) || w->contact.life || w->particles || w->turn ||
        p->render < tail || trial->samples.serviced_sound) {
        return false;
    }
    /* 21DC..7040 costs 1247 instead of the usual 1229. Normal
     * speed also restores the rate at 7058. 7120 returns to 294,
     * then 2E0 enters the common records loader through 2AA24. */
    uint64_t result = trial->engine.return_cycles + (p->render - tail) + 18;
    uint64_t disk = result + 21 + 4 * (v->rate == 30) + 27 + 2 + 20314 + 29 + 22920;
    if (timer.earliest + 2 * 0xcb735u <= disk || timer.latest >= trial->engine.entry_cycles) {
        return false;
    }
    *out = (KiCastleExit){result, disk, timer, (v->sector - 1) / 560};
    return true;
}
