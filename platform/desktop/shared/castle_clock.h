#pragma once
#include "runtime/ai_clock/castle_ready.h"
#include <inttypes.h>

/* Headless direct-selection diagnostic. Inputs describe the external
 * machine phase only. The session still shuffles the full ladder. */
static struct {
    KiArcadeAiFrame phase;
    KiArcadeAiTrial trial;
    KiCastleProvider provider;
    KiCastleBanks banks;
    uint32_t seed;
    bool active, reload;
} castleClock;

static KiClockBank castleBank(const char *path) {
    int size = 0;
    const uint8_t *data = ki_asset_load(path, &size);
    if (!data || size <= 0) {
        fprintf(stderr, "Missing Castle clock bank %s\n", path);
        exit(2);
    }
    return (KiClockBank){data, (size_t)size};
}

static void castleSession(void) {
    const char *arg = getenv("KI_CASTLE_PHASE");
    if (!arg) {
        return;
    }
    KiCastleSelection selection;
    uint64_t epoch;
    uint32_t count;
    char extra;
    if (!ki_desktop.options.headless || !ki_desktop.options.mute ||
        !ki_desktop.options.arcadeRequested || !ki_desktop.options.replay ||
        sscanf(arg, "%" SCNx32 ",%" SCNx64 ",%" SCNx64 ",%x,%" SCNx64 ",%u%c", &count, &epoch,
               &selection.timer, &selection.tick, &selection.now, &selection.cylinder,
               &extra) != 6 ||
        !ki_castle_select(selection, epoch, &castleClock.phase, &castleClock.seed) ||
        !castleClock.seed) {
        fprintf(stderr, "Invalid Castle selection phase or replay mode\n");
        exit(2);
    }
    /* 2AAB0 reads Count before the eight 2594C draws. */
    ki_desktop.session.rng = count | 0xaaaaaaaau;
    if (!castleClock.banks.stream.data) {
        castleClock.banks = (KiCastleBanks){.stream = castleBank("/fighter-stream.bin"),
                                            .glow = castleBank("/fighter-effects.bin"),
                                            .effects = castleBank("/hit-effects.bin"),
                                            .hud = castleBank("/hud.bin"),
                                            .combo = castleBank("/combo.bin")};
    }
    castleClock.reload = getenv("KI_CASTLE_RELOAD") != NULL;
    castleClock.active = true;
}

/* Reload on the first hit after the clocked CPU has taken control.
 * Rebuild into separate storage so cached pointers cannot survive. */
static bool castleReload(KiArcadeAi *driver, KiGame *game, KiPaletteRead64 reader) {
    size_t size = ki_arcade_ai_save_clocked(driver, game, &castleClock.phase, NULL, 0);
    if (!size) {
        return false;
    }
    uint8_t *bytes = malloc(size);
    KiArcadeAiTrial *trial = &castleClock.trial;
    memset(trial, 0, sizeof *trial);
    KiArcadeAiFrame phase;
    bool ok = bytes &&
              ki_arcade_ai_save_clocked(driver, game, &castleClock.phase, bytes, size) == size &&
              ki_arcade_ai_load_clocked(&trial->ai, &trial->game, &phase, bytes, size, reader, NULL,
                                        driver->trace);
    free(bytes);
    if (!ok) {
        return false;
    }
    *driver = trial->ai;
    *game = trial->game;
    castleClock.phase = phase;
    castleClock.reload = false;
    fprintf(stderr, "CASTLE_RELOAD tick=%u bytes=%zu\n", game->simulation.tick, size);
    return true;
}

static bool castleStep(KiArcadeAi *driver, KiGame *game, const KiTickInput *record, bool fight,
                       KiPaletteRead64 reader) {
    unsigned t = record->tick;
    uint64_t frame = castleClock.phase.frame;
    KiArcadeAiTrial *trial = &castleClock.trial;
    if (fight != (t >= KI_SESSION_CPU_START) || ki_desktop.session.bout ||
        ki_desktop.audioEnabled) {
        return false;
    }
    if (fight && castleClock.reload && game->combat.vitals[0].life_q8 < 0x7800 &&
        !castleReload(driver, game, reader)) {
        return false;
    }
    if (!fight) {
        KiCastleReady ready;
        KiCpuAiFrameWindow next;
        trial->ai = *driver;
        trial->game = *game;
        if (!ki_castle_ready_trial(&trial->ai, &trial->game, record, NULL, NULL, &castleClock.banks,
                                   game, &castleClock.phase, &ready, &next)) {
            return false;
        }
        *driver = trial->ai;
        *game = trial->game;
        castleClock.phase.frame = next.frame;
        castleClock.phase.timer = next.timer;
        castleClock.phase.flip = next.flip;
        fprintf(driver->trace, "CASTLE_READY %u %" PRIx64 " %" PRIx64 " %x\n", t, frame, next.gate,
                driver->rng_state);
    } else {
        KiArcadeAiModel model;
        unsigned entry;
        if (!ki_castle_clock_model(&castleClock.provider, &castleClock.banks, game, &model,
                                   &entry) ||
            !ki_arcade_ai_solve_frame(driver, game, ki_hit_effects_bank(), record, NULL, NULL,
                                      &castleClock.phase, entry, &model, trial)) {
            return false;
        }
        fprintf(driver->trace,
                "CASTLE_ACTIVE %u %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %x\n",
                t, frame, trial->engine.entry_cycles, trial->engine.return_cycles,
                trial->next.gate_before, trial->next.gate_after, driver->rng_state);
    }
    return true;
}
