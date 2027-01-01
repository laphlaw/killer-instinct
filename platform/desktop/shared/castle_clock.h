#pragma once
#include "runtime/ai_clock/layered_active.h"
#include "runtime/ai_clock/roof_opening.h"
#include <inttypes.h>

/* Headless direct-selection diagnostic. Inputs describe the external
 * machine phase only. The session still shuffles the full ladder. */
static struct {
    KiArcadeAiFrame phase;
    KiArcadeAiTrial trial;
    KiCastleProvider provider;
    KiLayeredProvider layers;
    KiLayeredAsset asset;
    KiLayeredInitial initial;
    unsigned stage, cpu;
    bool layered, rooftop;
    KiProjectedAsset source;
    KiProjectedDrawAsset mesh;
    KiProjectedDrawState visits;
    KiRoofClock roof;
    KiRoofTrial step;
    KiCastleBanks banks;
    uint64_t portrait_long;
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
    const char *pair = getenv("KI_CLOCK_PAIR");
    const char *portrait = getenv("KI_CASTLE_PORTRAIT");
    const char *prompt = getenv("KI_CASTLE_PROMPT");
    if (pair && !arg) {
        fprintf(stderr, "Diagnostic pair requires KI_CASTLE_PHASE\n");
        exit(2);
    }
    const char *movie = getenv("KI_CASTLE_MOVIE");
    if (!arg && !portrait && !movie) {
        return;
    }
    /* The paired MAME diagnostics change the CPU choice at 0490,
     * after the ladder was built and before the stage is initialized. */
    unsigned stage = KI1_STAGE_CASTLE_INTERIOR, cpu = KI_CHARACTER_SABREWULF;
    char trailing;
    if (pair &&
        (sscanf(pair, "%u,%u%c", &stage, &cpu, &trailing) != 2 || cpu >= KI_CHARACTER_COUNT ||
         stage == KI1_STAGE_CASTLE_INTERIOR || ki_stage_index_original(stage) < 0)) {
        fprintf(stderr, "Invalid diagnostic stage or character\n");
        exit(2);
    }
    castleClock.stage = stage;
    castleClock.cpu = cpu;
    castleClock.layered = stage == KI1_STAGE_COLISEUM || stage == KI1_STAGE_CANYON;
    KiCastleSelection selection;
    uint64_t epoch;
    uint32_t count;
    char extra;
    unsigned blink = 17;
    KiPortraitWork work;
    int size = 0;
    void *bank = NULL;
    if (portrait || movie) {
        bank = ki_asset_load("/selection-movies.bin", &size);
        bool decoded = bank && size > 0 && ki_movie_portrait_work(&work, bank, (size_t)size);
        if (movie) {
            free(bank);
        }
        if (!decoded || !ki_castle_movie_schedule(&work, &castleClock.portrait_long)) {
            fprintf(stderr, "Unsupported Castle movie timing\n");
            exit(2);
        }
        for (unsigned i = 0; i < KI_PORTRAIT_FRAMES; ++i) {
            fprintf(stderr, "CASTLE_DECODE %u %u %u\n", i, work.left[i], work.right[i]);
        }
    }
    if (movie) {
        /* Option-only replay. No selection epoch or fight clock. */
        if (arg || pair || portrait || prompt || !ki_desktop.options.headless ||
            !ki_desktop.options.mute || !ki_desktop.options.arcadeRequested ||
            !ki_desktop.options.replay || sscanf(movie, "%" SCNx32 "%c", &count, &extra) != 1) {
            fprintf(stderr, "Invalid Castle movie replay\n");
            exit(2);
        }
        ki_desktop.session.rng = count | 0xaaaaaaaau;
        return;
    }
    if (portrait) {
        uint64_t boot;
        unsigned passes;
        KiCastlePortrait prediction;
        bool invalid =
            arg || pair || prompt ||
            sscanf(portrait, "%" SCNx64 ",%" SCNx64 ",%" SCNx64 ",%x,%" SCNx64 ",%u,%u%c", &boot,
                   &epoch, &selection.timer, &selection.tick, &selection.now, &selection.cylinder,
                   &passes, &extra) != 7 ||
            boot < epoch || boot >= selection.timer;
        if (!invalid && (passes == 386 || passes == 387)) {
            KiCastleMoviePass history[21];
            invalid = !ki_castle_movie_tail(&selection, passes, &work, bank, (size_t)size, history);
            if (!invalid) {
                for (unsigned i = 0; i < 21; ++i) {
                    const KiCastleMoviePass *r = &history[i];
                    fprintf(stderr, "CASTLE_MOVIE_PASS %x %" PRIx64 " %" PRIx64 " %" PRIx64,
                            r->flip, r->video, r->portrait, r->wait);
                    for (unsigned j = 0; j < r->count; ++j) {
                        fprintf(stderr, " %" PRIx64, r->samples[j]);
                    }
                    fprintf(stderr, "\n");
                }
                passes += 21;
            }
        }
        if (invalid ||
            !ki_castle_portrait(&selection, passes, &work, bank, (size_t)size, &prediction)) {
            fprintf(stderr, "Unsupported Castle portrait phase\n");
            exit(2);
        }
        free(bank);
        blink = prediction.prompt;
        fprintf(stderr, "CASTLE_VIDEO %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 "\n",
                prediction.video, prediction.samples[0], prediction.samples[1],
                prediction.samples[2]);
        count = (uint32_t)((boot - epoch) >> 1);
    } else if (sscanf(arg, "%" SCNx32 ",%" SCNx64 ",%" SCNx64 ",%x,%" SCNx64 ",%u%c", &count,
                      &epoch, &selection.timer, &selection.tick, &selection.now,
                      &selection.cylinder, &extra) != 6) {
        fprintf(stderr, "Invalid Castle selection input\n");
        exit(2);
    }
    if (!ki_desktop.options.headless || !ki_desktop.options.mute ||
        !ki_desktop.options.arcadeRequested || !ki_desktop.options.replay ||
        !ki_direct_select(selection, epoch, stage, ki_character_original(cpu) - 1,
                          &castleClock.phase, &castleClock.seed) ||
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
    if (prompt &&
        (pair || (strcmp(prompt, "13") && strcmp(prompt, "14") && strcmp(prompt, "17")))) {
        fprintf(stderr, "Unsupported Castle display phase\n");
        exit(2);
    }
    castleClock.banks.initial_prompt = prompt ? (unsigned)atoi(prompt) : blink;
    if (portrait) {
        fprintf(stderr, "CASTLE_PORTRAIT %x %" PRIx64 " %x %" PRIx64 " %u\n", count,
                selection.timer, selection.tick, selection.now, blink);
    }
    if (castleClock.layered && castleClock.initial.original_stage != stage) {
        KiClockBank data =
            castleBank(stage == KI1_STAGE_COLISEUM ? "/reactor/cache.bin" : "/canyon/cache.bin");
        if (!ki_layered_asset_open(&castleClock.asset, &castleClock.initial, data.data,
                                   data.size) ||
            castleClock.initial.original_stage != stage) {
            fprintf(stderr, "Invalid layered clock assets\n");
            exit(2);
        }
    }
    castleClock.reload = getenv("KI_CASTLE_RELOAD") != NULL;
    castleClock.rooftop = stage == KI1_STAGE_CASTLE_ROOFTOP || stage == KI1_STAGE_CHICAGO_ROOFTOP ||
                          stage == KI1_STAGE_DESERT_ROOFTOP;
    if (castleClock.rooftop) {
        if (castleClock.source.original_stage != stage) {
            KiClockBank data = castleBank(stage == 6   ? "/stage6/cache.bin"
                                          : stage == 7 ? "/stage7/cache.bin"
                                                       : "/stage8/cache.bin");
            if (!ki_projected_asset_open(&castleClock.source, data.data, data.size, stage) ||
                !ki_projected_draw_asset_open(&castleClock.mesh, &castleClock.source)) {
                fprintf(stderr, "Invalid rooftop clock assets\n");
                exit(2);
            }
        }
        ki_projected_draw_state_init(&castleClock.visits, &castleClock.mesh);
        castleClock.roof =
            (KiRoofClock){.phase = castleClock.phase, .origin = castleClock.phase.timer.latest};
    }
    castleClock.active = true;
}

/* Reload on the first hit, or at tick 300 for a still untouched paired replay.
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

/* A trusted, same-process checkpoint. KAC holds the driver, game and
 * phase. The projected scheduler also owns the stable draw order and
 * the pending second pass. Clear the live scratch before continuing. */
static bool rooftopReload(KiArcadeAi *driver, KiGame *game, KiPaletteRead64 reader) {
    typedef struct {
        KiRoofGate boundary;
        uint64_t origin;
        unsigned pass;
        bool twice;
        KiProjectedDrawState visits;
    } Display;

    Display *saved = malloc(sizeof *saved);
    if (!saved) {
        return false;
    }
    KiRoofClock *clock = &castleClock.roof;
    saved->boundary = clock->boundary;
    saved->origin = clock->origin;
    saved->pass = clock->pass;
    saved->twice = clock->twice;
    saved->visits = castleClock.visits;
    castleClock.phase = clock->phase;
    bool ok = castleReload(driver, game, reader);
    if (ok) {
        memset(&castleClock.step, 0, sizeof castleClock.step);
        *clock = (KiRoofClock){castleClock.phase, saved->boundary, saved->origin, saved->pass,
                               saved->twice};
        castleClock.visits = saved->visits;
        castleClock.reload = true;
    }
    free(saved);
    return ok;
}

/* The headless session records requests without opening an audio device. */
static void castleSound(void *context, const KiSoundEvent *event) {
    const KiArcadeAi *driver = context;
    fprintf(driver->trace, "CASTLE_SOUND %u %x %u %u %u %u %u\n", event->tick, event->source,
            event->value, event->character, event->side, event->direct, event->suppression);
}

static bool castleStep(KiArcadeAi *driver, KiGame *game, const KiTickInput *record, bool fight,
                       KiPaletteRead64 reader, KiSoundSink sound, void *context) {
    unsigned t = record->tick;
    uint64_t frame = castleClock.phase.frame;
    KiArcadeAiTrial *trial = &castleClock.trial;
    if (fight != (t >= KI_SESSION_CPU_START) || ki_desktop.session.bout ||
        ki_desktop.audioEnabled) {
        return false;
    }
    if (castleClock.rooftop) {
        /* The ordinary scene initializer pre-renders one camera update.
         * The clocked READY loop owns the first display itself. */
        if (!t) {
            bool boot =
                castleClock.stage == 6
                    ? ki_projected_scene6_boot(&game->projected_scene6, &castleClock.source)
                : castleClock.stage == 7
                    ? ki_projected_scene7_boot(&game->projected_scene7, &castleClock.source)
                    : ki_projected_scene8_boot(&game->projected_scene8, &castleClock.source);
            if (!boot) {
                return false;
            }
        }
        if (fight && castleClock.reload && !rooftopReload(driver, game, reader)) {
            return false;
        }
        KiRoofTrial *step = &castleClock.step;
        KiRoofClock *clock = &castleClock.roof;
        bool ok = (fight ? ki_roof_advance : ki_roof_opening_trial)(
            step, driver, game, &castleClock.banks, &castleClock.mesh, &castleClock.visits, clock,
            record);
        if (!ok) {
            return false;
        }
        if (fight) {
            ki_arcade_ai_publish_update(driver, game, record, sound, context, &step->update);
        } else if (!ki_arcade_ai_publish_ready(driver, game, sound, context, &step->update)) {
            return false;
        }
        uint64_t start = clock->boundary.extra ? clock->boundary.extra : clock->phase.frame;
        *clock = step->next;
        castleClock.visits = step->visits;
        KiCpuAiTimerWindow timer = step->poll ? clock->phase.timer : clock->boundary.timer;
        fprintf(driver->trace,
                "ROOF %u %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64
                " %" PRIx64 " %" PRIx64 " %x %x %x\n",
                t, start, fight ? step->update.engine.entry_cycles : 0,
                fight ? step->update.engine.return_cycles : 0, step->gate, step->poll,
                step->poll ? clock->phase.frame : clock->boundary.extra, timer.earliest,
                timer.latest, timer.tick, clock->phase.flip, driver->rng_state);
        return true;
    }
    if (fight && castleClock.reload &&
        (game->combat.vitals[0].life_q8 < 0x7800 ||
         (castleClock.stage != KI1_STAGE_CASTLE_INTERIOR && t == 300)) &&
        !castleReload(driver, game, reader)) {
        return false;
    }
    if (!fight) {
        KiCastleReady ready;
        KiPlanarReady planar;
        KiCpuAiFrameWindow next;
        trial->sound_count = 0;
        trial->ai = *driver;
        trial->game = *game;
        bool ok;
        if (castleClock.stage == KI1_STAGE_CASTLE_INTERIOR) {
            ok = ki_castle_ready_trial(&trial->ai, &trial->game, record, ki_arcade_ai_trial_sound,
                                       trial, &castleClock.banks, game, &castleClock.phase, &ready,
                                       &next);
        } else if (castleClock.layered) {
            ok = ki_layered_ready_trial(&trial->ai, &trial->game, record, &castleClock.banks,
                                        &castleClock.asset, &castleClock.phase, &planar, &next,
                                        ki_arcade_ai_trial_sound, trial);
        } else {
            ok = ki_planar_ready_trial(&trial->ai, &trial->game, record, &castleClock.banks,
                                       &castleClock.phase, &planar, &next, ki_arcade_ai_trial_sound,
                                       trial);
        }
        if (!ok || !ki_arcade_ai_publish_ready(driver, game, sound, context, trial)) {
            return false;
        }
        castleClock.phase.frame = next.frame;
        castleClock.phase.timer = next.timer;
        castleClock.phase.flip = next.flip;
        fprintf(driver->trace, "CASTLE_READY %u %" PRIx64 " %" PRIx64 " %x\n", t, frame, next.gate,
                driver->rng_state);
    } else {
        KiArcadeAiModel model;
        unsigned entry;
        if (castleClock.stage == KI1_STAGE_ALTAR) {
            KiCpuAiTimerWindow work;
            if (!ki_altar_trial(trial, &work, &castleClock.provider, driver, game,
                                &castleClock.banks, record, &castleClock.phase)) {
                return false;
            }
            castleClock.phase.frame = trial->next.frame;
            castleClock.phase.timer = trial->next.timer;
            castleClock.phase.flip = trial->next.flip;
            ki_arcade_ai_publish_update(driver, game, record, sound, context, trial);
        } else {
            bool ok = castleClock.layered
                          ? ki_layered_clock_model(&castleClock.layers, &castleClock.banks,
                                                   &castleClock.asset, game, &model, &entry)
                          : ki_castle_clock_model(&castleClock.provider, &castleClock.banks, game,
                                                  &model, &entry);
            if (castleClock.stage == KI1_STAGE_CASTLE_INTERIOR) {
                castleClock.provider.timer = &castleClock.phase.timer;
            }
            KiCpuAiTimerWindow prior = castleClock.phase.timer;
            if (!ok ||
                !ki_arcade_ai_solve_frame(driver, game, ki_hit_effects_bank(), record, sound,
                                          context, &castleClock.phase, entry, &model, trial)) {
                return false;
            }
            if (castleClock.stage == KI1_STAGE_CASTLE_INTERIOR) {
                ki_castle_decode_timer(&castleClock.provider, &castleClock.phase.timer, prior,
                                       trial);
                fprintf(driver->trace, "CASTLE_TIMER %u %" PRIx64 " %" PRIx64 " %x\n", t,
                        castleClock.phase.timer.earliest, castleClock.phase.timer.latest,
                        castleClock.phase.timer.tick);
            }
        }
        fprintf(driver->trace,
                "CASTLE_ACTIVE %u %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %x\n",
                t, frame, trial->engine.entry_cycles, trial->engine.return_cycles,
                trial->next.gate_before, trial->next.gate_after, driver->rng_state);
    }
    return true;
}
