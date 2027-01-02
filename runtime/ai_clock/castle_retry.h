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
                                  const KiArcadeAiTrial *trial, KiCpuAiTimerWindow timer,
                                  bool after_records_write) {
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
    /* 2EBC8 checks the opposite bank's dirty spans (1,1,4,1).
     * Clean bank 1 reaches the first 2D040 read via 2E7E0 after
     * four checks, with 13 cycles per additional sector. The
     * records write at 2EFC0 flips to bank 2. Its first dirty
     * span reads immediately via 2EBB0, taking the two extra
     * instructions in the 2D774 low-bit test. */
    unsigned directory = after_records_write ? 3 + 4 + 15 + 25 + 4
                                             : 3 + 16 + 4 * (15 + 23 + 4) + 3 * 13 + 4 + 2 + 8;
    uint64_t disk =
        result + 21 + 4 * (v->rate == 30) + 27 + 2 + 20314 + 29 + 22680 + directory;
    if (timer.earliest + 2 * 0xcb735u <= disk || timer.latest >= trial->engine.entry_cycles) {
        return false;
    }
    *out = (KiCastleExit){result, disk, timer, (v->sector - 1) / 560};
    return true;
}

/* Starting at 2D940, follow the two directory reads, title image,
 * palette and records sectors. The outgoing video poll returns at
 * 1264C, eleven cycles before the first 278EC records pass. */
static inline bool ki_castle_records_bank(KiCastleSelection *state, uint64_t reads[5],
                                          bool after_records_write) {
    KiCastleSelection c = *state;
    unsigned base = after_records_write ? 12 : 5;
    const unsigned sectors[] = {base, base + 6, 0x1adb0, 0xa50, base + 2};
    static const unsigned sizes[] = {1, 1, 0x119e, 10, 4};
    /* Final transfer to 27874, records setup to 23008, page
     * initialization to 12614, then the first 12638 poll. */
    unsigned gaps[] = {679, 10822, 398, 867, 13945 + 54 + 230442 + 10};
    if (after_records_write) {
        /* Between the dirty reads of sectors 0 and 6, finish 2EBB8
         * and check spans 1, 2..5, 6 in place of 2E7E8..2E804.
         * Then 2E7C8 hits the cache twice. Skipping slot zero for
         * the second lookup costs another 40 cycles at 2D068. */
        gaps[0] += 4 + 3 * (4 + 15 + 25 + 4) + 3 * 13 - 7;
        gaps[1] += 4 + 4 + 2 + 8 + 91 + 7 + 91 + 40;
    }
    for (unsigned i = 0; i < 5; ++i) {
        if (reads) {
            reads[i] = c.now;
        }
        if (!castle_start_read(&c, sectors[i], sizes[i]) ||
            !ki_selection_work(&c, gaps[i], 0)) {
            return false;
        }
    }
    if (!ki_selection_wait(&c) || !ki_selection_work(&c, 11, 0)) {
        return false;
    }
    *state = c;
    return true;
}

static inline bool ki_castle_records(KiCastleSelection *state, uint64_t reads[5]) {
    return ki_castle_records_bank(state, reads, false);
}
