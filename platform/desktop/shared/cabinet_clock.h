#pragma once
#include "clock_banks.h"
#include "runtime/ai_clock/selection_clock.h"
#include "runtime/ai_clock/selection_title_ui.h"

/* A paid cold start has a deterministic Count epoch. Observe the session
 * before it consumes menu edges. Free play keeps its independent ladder. */
typedef struct {
    KiTitleInputs inputs;
    KiArcadeAiFrame phase;
    uint32_t seed;
    unsigned prompt, credits;
    bool ended, pending, active;
} CabinetClock;

static CabinetClock cabinetClock;
static KiCastleBanks cabinetBanks;
static KiBoutScratch cabinetScratch;
static KiBoutClock cabinetBout;

static bool cabinetPredict(CabinetClock *clock, unsigned confirm) {
    int bannerBytes = 0, uiBytes = 0, movieBytes = 0;
    void *banner = ki_asset_load("/cabinet-title.bin", &bannerBytes);
    void *ui = ki_asset_load("/selection-ui.bin", &uiBytes);
    void *movie = ki_asset_load("/selection-movies.bin", &movieBytes);
    KiCastleSelection selection;
    KiPortraitWork work;
    KiCastleMoviePass history[47];
    KiCastlePortrait prediction;
    unsigned passes;
    bool ok = banner && ui && movie && bannerBytes > 0 && uiBytes > 0 && movieBytes > 0 &&
              ki_selection_title_ui(&selection, clock->inputs, banner, bannerBytes, ui, uiBytes, NULL) &&
              ki_selection_until_load_ui(&selection, clock->inputs.start, confirm, ui, uiBytes,
                                          &passes, NULL) &&
              ki_movie_portrait_work(&work, movie, movieBytes) &&
              ki_castle_movie_tail(&selection, passes, &work, movie, movieBytes, ui, uiBytes,
                                   -1, history) &&
              ki_castle_portrait(&selection, passes + 47, &work, movie, movieBytes, &history[46],
                                 &prediction) &&
              ki_direct_select(selection, ki_cold_count_epoch(), KI1_STAGE_CASTLE_INTERIOR,
                               ki_character_original(KI_CHARACTER_SABREWULF) - 1,
                               &clock->phase, &clock->seed) && clock->seed;
    free(movie);
    free(ui);
    free(banner);
    if (ok) {
        clock->prompt = prediction.prompt;
    }
    return ok;
}

static void cabinetObserve(KiSession *s, const unsigned held[2], const unsigned pressed[2]) {
    CabinetClock *c = &cabinetClock;
    if (c->ended) {
        return;
    }
    if (!s->cabinet || s->cabinet_freeplay || s->bout || s->continuing || s->input_player ||
        s->mode != KI_SESSION_ARCADE || held[1] || s->ticks > 2000 ||
        (s->coin_edges & 2) || (s->start_edges & 2)) {
        c->ended = true;
        return;
    }
    if (!c->inputs.start) {
        if (held[0] || (s->coin_edges && c->credits == 2)) {
            c->ended = true;
            return;
        }
        if (s->coin_edges) {
            c->inputs.coin[c->credits++] = s->ticks;
        }
        if (s->start_edges) {
            if (c->credits != 2 || s->phase != KI_SESSION_TITLE) {
                c->ended = true;
                return;
            }
            c->inputs.start = s->ticks;
        }
        return;
    }
    if (s->coin_edges || s->start_edges || s->phase != KI_SESSION_SELECT ||
        s->characters[0] != KI_CHARACTER_COMBO || (held[0] & ~16u)) {
        c->ended = true;
        return;
    }
    if (pressed[0] == 16) {
        c->ended = true;
        if (cabinetPredict(c, s->ticks)) {
            /* 2AAB0 seeds the eight ordinary shuffle draws. */
            s->rng = (uint32_t)((ki_fresh_boot_sample() - ki_cold_count_epoch()) >> 1) |
                     0xaaaaaaaau;
            c->pending = true;
        }
    }
}

static bool cabinetStep(KiArcadeAi *driver, KiGame *game, const KiTickInput *input,
                        KiSoundSink sound) {
    if (!input->tick) {
        if (!loadClockBanks(&cabinetBanks) ||
            !ki_bout_clock_start(&cabinetBout, game, &cabinetClock.phase, NULL)) {
            return false;
        }
        cabinetBanks.initial_prompt = cabinetClock.prompt;
        cabinetBanks.motion = ki_stage_motion_maps(cabinetBout.stage, &cabinetBanks.motion_count);
        cabinetBanks.motion_stage = cabinetBout.stage;
    }
    uint64_t frame = cabinetBout.time.phase.frame;
    if (!ki_bout_clock_step(&cabinetBout, &cabinetScratch, driver, game, input, &cabinetBanks,
                              NULL, NULL, sound ? sound : castleSound, sound ? NULL : driver)) {
        return false;
    }
    traceFlatClock(driver, &cabinetBout, &cabinetScratch, input->tick, frame);
    return true;
}
