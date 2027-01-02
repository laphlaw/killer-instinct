#pragma once
#include "clock_banks.h"
#include "runtime/ai_clock/paid_retry.h"
#include "runtime/ai_clock/castle_retry.h"
#include "runtime/ai_clock/selection_clock.h"
#include "runtime/ai_clock/selection_title_ui.h"

/* An explicit cabinet cold start has a deterministic Count epoch. Observe the session
 * before it consumes menu edges. The native menu keeps its own ladder. */
typedef struct {
    KiTitleInputs inputs;
    KiArcadeAiFrame phase;
    KiCastleSelection selection, records;
    KiPaidRetry retry;
    KiCastleSelection reselect;
    unsigned retryPass, retryCoins, retryStart, retryPrompt, backdrop;
    uint32_t retryRng;
    uint8_t retainedBats;
    uint32_t seed;
    unsigned prompt, credits, skip, opponent, stage;
    bool ended, pending, active, fast;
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
    KiSelectionPages pages;
    unsigned passes;
    clock->opponent = clock->skip ? KI_CHARACTER_THUNDER : KI_CHARACTER_SABREWULF;
    clock->stage = clock->skip ? KI1_STAGE_CANYON : KI1_STAGE_CASTLE_INTERIOR;
    bool ok =
        banner && ui && movie && bannerBytes > 0 && uiBytes > 0 && movieBytes > 0 &&
        ki_selection_title_start(clock->skip, &pages, &selection, clock->inputs, banner,
                                 bannerBytes, ui, uiBytes, NULL) &&
        ki_selection_load_pages(pages, &selection, clock->inputs.start, confirm, ui, uiBytes,
                                &passes, NULL) &&
        ki_movie_pair_work(&work, movie, movieBytes, clock->opponent) &&
        ki_castle_movie_history(&pages, &prediction, &selection, passes, &work, movie, movieBytes,
                                ui, uiBytes, -1, history) &&
        ki_direct_select(selection, ki_cold_count_epoch(), clock->stage,
                         ki_character_original(clock->opponent) - 1, &clock->phase, &clock->seed) &&
        clock->seed;
    free(movie);
    free(ui);
    free(banner);
    if (ok) {
        clock->backdrop = passes + 2;
        clock->selection = selection;
        clock->prompt = prediction.prompt;
    }
    return ok;
}

/* A final-poll speed chord leaves all earlier decoder deadlines intact.
 * Other option timing and movie skips remain outside this clock. */
static bool cabinetContinue(CabinetClock *clock, const KiSession *s, const unsigned held[2]) {
    if (s->coin_edges || s->start_edges) {
        return false;
    }
    if (s->phase == KI_SESSION_CONFIRM || (!held[0] && !held[1])) {
        return true;
    }
    if (clock->retryStart || clock->skip || clock->fast || s->phase != KI_SESSION_VERSUS_MOVIE || !s->portrait_long ||
        s->portrait_skip || s->portrait_press || s->portrait_starts || held[0] != 0x72 ||
        held[1] != 0x72) {
        return false;
    }
    unsigned remaining;
    unsigned frame = ki_session_portrait_frame(s, &remaining);
    if (frame + 1 != KI_PORTRAIT_FRAMES || !ki_session_portrait_poll(s, frame, remaining)) {
        return false;
    }
    KiCastleSelection c = clock->selection;
    /* Two option stores through 25E7C add four cycles per port before
     * 2B3BC. The second test and grant through 2B928 add another five. */
    c.now += 2 * 4 + 5;
    if (!ki_direct_select(c, ki_cold_count_epoch(), KI1_STAGE_CASTLE_INTERIOR,
                          ki_character_original(KI_CHARACTER_SABREWULF) - 1, &clock->phase,
                          &clock->seed) ||
        !clock->seed) {
        return false;
    }
    /* The E568 rate selection executes E57C and E580 after the last
     * transfer. A timer service during final setup is unsupported. */
    clock->phase.frame += 2;
    clock->fast = true;
    return clock->phase.frame < clock->phase.timer.earliest + 2 * 0xcb735u;
}

static void cabinetRetryTrace(const char *event, uint64_t stamp) {
    if (ki_desktop.options.aiTrace) {
        fprintf(ki_desktop.options.aiTrace, "RETRY_%s %" PRIx64 "\n", event, stamp);
    }
}

static void cabinetRetry(CabinetClock *c, const KiSession *s, const unsigned held[2]) {
    if (!c->records.now || s->phase != KI_SESSION_CONTINUE) {
        return;
    }
    if (s->start_edges & 2 || s->coin_edges & 2 || held[0] || held[1] ||
        ki_session_credit_price(s) != 2 || s->cabinet_freeplay) {
        c->records.now = 0;
        return;
    }
    if (s->continue_wait > 80) {
        if (s->start_edges || s->coin_edges) {
            c->records.now = 0;
        }
        return;
    }
    unsigned frame = c->records.now / KI_TITLE_VIDEO + 1 + c->retryPass++;
    if (s->coin_edges) {
        if (c->retryCoins == 2) {
            c->records.now = 0;
            return;
        }
        c->retry.inputs.coin[c->retryCoins++] = frame;
    }
    if (!s->start_edges) {
        return;
    }
    if (s->continue_wait) {
        c->retry.skip = frame;
        return;
    }
    KiCastleSelection next = c->records;
    c->records.now = 0;
    if (c->retryCoins != 2 || s->credits != 2) {
        return;
    }
    c->retry.inputs.start = frame;
    int size = 0;
    const uint8_t *ui = ki_asset_load("/selection-ui.bin", &size);
    if (ui && size > 18720 &&
        ki_paid_retry(&next, c->retry, (KiSelectionFonts){ui + 18720, size - 18720},
                      cabinetRetryTrace)) {
        c->retryStart = s->ticks;
        c->reselect = next;
        cabinetRetryTrace("SELECT", next.now);
    }
    free((void *)ui);
}

/* The records writes finish at 22E74. The first selection wait
 * follows 291 cycles later. Late inputs retain the native menu clock. */
static bool cabinetReselect(CabinetClock *c, unsigned elapsed) {
    KiCastleSelection next = c->reselect;
    unsigned confirm = c->retry.inputs.start + elapsed;
    /* The first two transition draws each cross another video edge. */
    unsigned first = next.now / KI_TITLE_VIDEO + 3;
    if (c->retainedBats != 7 || confirm <= first || !ki_selection_work(&next, 291 + 12, 0) ||
        !ki_selection_wait(&next)) {
        return false;
    }
    int size = 0, bytes = 0;
    uint8_t *ui = ki_asset_load("/selection-ui.bin", &size);
    void *movie = ki_asset_load("/selection-movies.bin", &bytes);
    KiSelectionPages pages = {.flip = (10 + c->retryPass) % 51,
                              .prior_backdrop = c->backdrop, .prompt = c->retryPrompt};
    KiSelectionSource source = {.fonts = {ui && size > 18720 ? ui + 18720 : NULL,
                                         size > 18720 ? size - 18720 : 0},
                                .retry = &ki_retry_shape};
    unsigned passes;
    KiPortraitWork work;
    KiCastleMoviePass history[47];
    KiCastlePortrait prediction;
    bool ok = source.fonts.bank && movie && bytes > 0 &&
              ki_selection_source_until_load(&next, first, confirm, &source, pages, ui, size,
                                             &passes, cabinetRetryTrace) &&
              ki_movie_pair_work(&work, movie, bytes, c->opponent) &&
              ki_castle_movie_history(&pages, &prediction, &next, passes, &work, movie, bytes, ui,
                                      size, -1, history) &&
              ki_select_with_rng(next, ki_cold_count_epoch(), c->stage,
                                 ki_character_original(c->opponent) - 1, c->retryRng, 2,
                                 &c->phase, &c->seed) && c->seed;
    free(movie);
    free(ui);
    if (ok) {
        c->selection = next;
        c->prompt = prediction.prompt;
        c->fast = false;
        cabinetRetryTrace("04C4", next.now);
        cabinetRetryTrace("SEED", c->seed);
        cabinetRetryTrace("READY", c->phase.frame);
    }
    return ok;
}

static void cabinetObserve(KiSession *s, const unsigned held[2], const unsigned pressed[2]) {
    CabinetClock *c = &cabinetClock;
    if (c->ended) {
        if (c->reselect.now) {
            if (!s->continuing || s->phase != KI_SESSION_SELECT || s->characters[0] != KI_CHARACTER_COMBO ||
                held[1] || (held[0] & ~16u) || s->coin_edges || s->start_edges) {
                c->reselect.now = 0;
            } else if (pressed[0] == 16) {
                c->pending = cabinetReselect(c, s->ticks - c->retryStart);
                c->reselect.now = 0;
            }
        } else {
            cabinetRetry(c, s, held);
        }
        return;
    }
    if (!s->cabinet || s->cabinet_freeplay != ki_desktop.options.cabinetFree || s->bout ||
        s->continuing || s->input_player || s->mode != KI_SESSION_ARCADE || held[1] ||
        s->ticks > 2000 || (s->coin_edges & 2) || (s->start_edges & 2)) {
        c->ended = true;
        return;
    }
    if (!c->inputs.start) {
        if (held[0] || (s->coin_edges && (s->cabinet_freeplay || c->credits == 2))) {
            c->ended = true;
            return;
        }
        if (s->coin_edges) {
            c->inputs.coin[c->credits++] = s->ticks;
        }
        if (s->start_edges) {
            if (s->cabinet_freeplay && !c->skip && ki_session_attract(s)) {
                c->skip = s->ticks;
                return;
            }
            if ((s->cabinet_freeplay ? !c->skip : c->credits != 2) ||
                s->phase != KI_SESSION_TITLE) {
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
            s->rng =
                (uint32_t)((ki_fresh_boot_sample() + s->cabinet_freeplay - ki_cold_count_epoch()) >>
                           1) |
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
        cabinetBanks.retained_bats = cabinetClock.retainedBats;
        cabinetBanks.initial_prompt = cabinetClock.prompt & 31;
        cabinetBanks.freeplay = cabinetClock.skip != 0;
        cabinetBanks.motion = ki_stage_motion_maps(cabinetBout.stage, &cabinetBanks.motion_count);
        cabinetBanks.motion_stage = cabinetBout.stage;
    }
    KiCpuAiTimerWindow prior = cabinetBout.time.phase.timer;
    uint64_t frame = cabinetBout.time.phase.frame;
    if (!ki_bout_clock_step(&cabinetBout, &cabinetScratch, driver, game, input, &cabinetBanks,
                            ki_stage_layered_asset(cabinetBout.stage), NULL,
                            sound ? sound : castleSound, sound ? NULL : driver)) {
        return false;
    }
    KiCastleExit loss;
    if (cabinetBout.stage == KI1_STAGE_CASTLE_INTERIOR && input->tick >= KI_SESSION_CPU_START &&
        ki_castle_exit(&loss, game, &cabinetScratch.flat.layers.base, &cabinetScratch.flat.update,
                       prior, cabinetClock.retryStart != 0)) {
        fprintf(driver->trace, "CASTLE_EXIT %x %" PRIx64 " %" PRIx64 " %x\n", input->tick,
                loss.result, loss.disk, loss.cylinder);
        cabinetClock.records = (KiCastleSelection){0};
        KiCastleSelection records = {loss.disk, prior.latest, prior.tick, loss.cylinder};
        if (prior.earliest == prior.latest && cabinetClock.retryStart) {
            /* Verify the second records boundary without reusing
             * the first retry's menu inputs for another Continue. */
            if (ki_castle_records_bank(&records, NULL, true)) {
                fprintf(driver->trace, "CASTLE_RETRY_RECORDS %" PRIx64 " %" PRIx64 " %x\n",
                        records.now, records.timer, records.tick);
            }
        } else if (prior.earliest == prior.latest) {
            /* A rejected projection leaves the former screen anchor
             * in the actor slot. Only its clipping class affects a
             * zero-scale submission. Require all three to be interior. */
            for (unsigned i = 6; i <= 8; ++i) {
                const KiEffect *e = &game->effects.actors[i];
                if (e->sx < (2 << 16) || e->sx >= (318 << 16) ||
                    e->sy < 0 || e->sy >= (239 << 16)) {
                    continue;
                }
                cabinetClock.retainedBats |= 1u << (i - 6);
            }
            cabinetClock.retryRng = driver->rng_state;
            cabinetClock.retryPrompt = (cabinetClock.prompt + input->tick) & 31;
            if (ki_castle_records(&records, NULL)) {
                cabinetClock.records = records;
                fprintf(driver->trace, "CASTLE_RECORDS %" PRIx64 " %" PRIx64 " %x\n",
                        records.now, records.timer, records.tick);
            }
        }
    }
    traceFlatClock(driver, &cabinetBout, &cabinetScratch, input->tick, frame);
    return true;
}
