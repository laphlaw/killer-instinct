#pragma once
#include "runtime/ai_clock/bout.h"
#include "runtime/ai_clock/selection_clock.h"
#include "runtime/ai_clock/selection_title.h"
#include <inttypes.h>
#include <limits.h>

/* Headless direct-selection diagnostic. Inputs describe the external
 * machine phase only. The session still shuffles the full ladder. */
static struct {
    KiArcadeAiFrame phase;
    KiBoutClock live;
    KiBoutScratch scratch;
    KiLayeredAsset asset;
    KiLayeredInitial initial;
    unsigned stage, cpu;
    bool layered, rooftop;
    KiProjectedAsset source;
    KiProjectedDrawAsset mesh;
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
    return (KiClockBank){.data = data, .size = (size_t)size};
}

/* Body and glow are consumed serially, including after a restore. Seek
 * independently of the renderer and never retain a borrowed frame. */
static const uint8_t *castleReadFrame(void *context, size_t offset, size_t bytes) {
    static uint8_t frame[12 * 1024];
    int handle = *(const int *)context;
    if (bytes > sizeof frame || offset > INT_MAX || ki_asset_seek(handle, (int)offset, SEEK_SET) ||
        ki_asset_read(frame, 1, (int)bytes, handle) != (int)bytes) {
        return NULL;
    }
    return frame;
}

static KiClockBank castleStream(const char *path, int *handle, const char *magic) {
    *handle = ki_asset_open(path);
    uint8_t header[16];
    if (*handle < 0 || ki_asset_read(header, 1, sizeof header, *handle) != sizeof header ||
        memcmp(header, magic, 4)) {
        fprintf(stderr, "Invalid clock stream %s\n", path);
        exit(2);
    }
    size_t bytes =
        (size_t)header[12] << 24 | (size_t)header[13] << 16 | (size_t)header[14] << 8 | header[15];
    return (KiClockBank){.size = bytes, .read = castleReadFrame, .context = handle};
}

/* Private diagnostic inputs are original media, never timer values.
 * Only the verified fresh cabinet pulses and stationary P1 route apply. */
static bool castleReadMedia(const char *key, long offset, void *dst, size_t bytes) {
    const char *name = getenv(key);
    FILE *f = name ? fopen(name, "rb") : NULL;
    if (!f) {
        return false;
    }
    bool ok = !fseek(f, offset, SEEK_SET) && fread(dst, 1, bytes, f) == bytes;
    return !fclose(f) && ok;
}

static bool castleColdSelection(KiCastleSelection *s, const uint8_t *movies, size_t bytes,
                                unsigned confirm, unsigned *passes) {
    uint8_t *ram = malloc(KI_TITLE_RAM);
    uint8_t clip[50 * 512];
    int size = 0;
    void *ui = ki_asset_load("/selection-ui.bin", &size);
    bool valid = ram && ui && size > 0 &&
                 castleReadMedia("KI_CASTLE_SELECTION_RAM", 0, ram, KI_TITLE_RAM) &&
                 castleReadMedia("KI_CASTLE_DISK", 0x3d718L * 512, clip, sizeof clip) &&
                 ki_selection_title(s, ram, KI_TITLE_RAM, clip, sizeof clip, movies, bytes, NULL) &&
                 ki_selection_until_load_ui(s, 700, confirm, ui, size, passes, NULL);
    free(ui);
    free(ram);
    return valid;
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
        bool invalid = arg || pair || prompt, load = false;
        if (!invalid && !strncmp(portrait, "boot,", 5)) {
            unsigned confirm;
            epoch = ki_cold_count_epoch();
            boot = ki_fresh_boot_sample();
            invalid = sscanf(portrait + 5, "%u%c", &confirm, &extra) != 1 ||
                      !castleColdSelection(&selection, bank, size, confirm, &passes);
            if (!invalid) {
                load = true;
                fprintf(stderr, "CASTLE_BOOT %" PRIx64 " %" PRIx64 " %x %x %x\n",
                        selection.timer, selection.now, selection.tick, selection.cylinder, passes);
            }
        } else if (!invalid && !strncmp(portrait, "start,", 6)) {
            unsigned start, confirm, pairs;
            epoch = ki_cold_count_epoch();
            boot = ki_fresh_boot_sample();
            invalid = sscanf(portrait + 6, "%" SCNx64 ",%" SCNx64 ",%u,%u,%u%c",
                             &selection.timer, &selection.now, &start, &confirm, &pairs,
                             &extra) != 5 ||
                      !ki_cold_portrait_state(&selection, boot, cpu) ||
                      !ki_cold_prompt_passes(selection.now, start, confirm, pairs,
                                             castleClock.portrait_long, &passes);
            if (!invalid) {
                load = pairs == 0;
                if (load) {
                    selection.cylinder = KI_TITLE_LAST_SECTOR / 560;
                }
                fprintf(stderr, "CASTLE_START %" PRIx64 " %" PRIx64 " %x %x %x\n", boot,
                        epoch, selection.tick, selection.cylinder, passes);
            }
        } else if (!invalid && !strncmp(portrait, "cold,", 5)) {
            invalid =
                sscanf(portrait + 5, "%" SCNx64 ",%" SCNx64 ",%" SCNx64 ",%" SCNx64 ",%u%c", &boot,
                       &epoch, &selection.timer, &selection.now, &passes, &extra) != 5 ||
                !ki_cold_portrait_state(&selection, boot, cpu);
            if (!invalid) {
                fprintf(stderr, "CASTLE_COLD %x %x\n", selection.tick, selection.cylinder);
            }
        } else if (!invalid) {
            invalid = sscanf(portrait, "%" SCNx64 ",%" SCNx64 ",%" SCNx64 ",%x,%" SCNx64 ",%u,%u%c",
                             &boot, &epoch, &selection.timer, &selection.tick, &selection.now,
                             &selection.cylinder, &passes, &extra) != 7;
        }
        KiCastleMoviePass proof = {0};
        invalid = invalid || boot < epoch || boot >= selection.timer;
        if (!invalid && (load || passes == 362 || passes == 363 || passes == 386 || passes == 387)) {
            int first = load ? -1 : passes < 386 ? 1 : 25;
            KiCastleMoviePass history[47];
            int ui_size = 0;
            void *ui = ki_asset_load("/selection-ui.bin", &ui_size);
            invalid = !ui || ui_size <= 0 ||
                      !ki_castle_movie_tail(&selection, passes, &work, bank, (size_t)size, ui,
                                            (size_t)ui_size, first, history);
            free(ui);
            if (!invalid) {
                for (int i = 0; i < 46 - first; ++i) {
                    const KiCastleMoviePass *r = &history[i];
                    fprintf(stderr, "CASTLE_MOVIE_PASS %x %" PRIx64 " %" PRIx64 " %" PRIx64,
                            r->flip, r->video, r->portrait, r->wait);
                    for (unsigned j = 0; j < r->count; ++j) {
                        fprintf(stderr, " %" PRIx64, r->samples[j]);
                    }
                    fprintf(stderr, "\n");
                }
                proof = history[45 - first];
                passes += 46 - first;
            }
        }
        invalid = invalid || !ki_castle_portrait(&selection, passes, &work, bank, (size_t)size,
                                                 proof.wait ? &proof : NULL, &prediction);
        if (invalid) {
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
    if (!castleClock.banks.stream.read) {
        static int body, glow;
        castleClock.banks =
            (KiCastleBanks){.stream = castleStream("/fighter-stream.bin", &body, "KIFB"),
                            .glow = castleStream("/fighter-effects.bin", &glow, "KIFE"),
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
    castleClock.rooftop = ki_bout_projected(stage);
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
    }
    castleClock.active = true;
}

/* Reload on the first hit, or at tick 300 for a still untouched paired replay.
 * Rebuild into separate storage so cached pointers cannot survive. */
static bool castleReload(KiArcadeAi *driver, KiGame *game, KiPaletteRead64 reader) {
    size_t size = ki_arcade_ai_save_clocked(driver, game, &castleClock.live.time.phase, NULL, 0);
    if (!size) {
        return false;
    }
    uint8_t *bytes = malloc(size);
    KiArcadeAiTrial *trial = &castleClock.scratch.flat.update;
    memset(trial, 0, sizeof *trial);
    KiArcadeAiFrame phase;
    bool ok = bytes &&
              ki_arcade_ai_save_clocked(driver, game, &castleClock.live.time.phase, bytes, size) ==
                  size &&
              ki_arcade_ai_load_clocked(&trial->ai, &trial->game, &phase, bytes, size, reader, NULL,
                                        driver->trace);
    free(bytes);
    if (!ok) {
        return false;
    }
    *driver = trial->ai;
    *game = trial->game;
    castleClock.live.tick = game->simulation.tick;
    castleClock.live.time.phase = phase;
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
        KiRoofOrder draw_order;
    } Display;

    Display *saved = malloc(sizeof *saved);
    if (!saved) {
        return false;
    }
    KiRoofClock *clock = &castleClock.live.time;
    saved->boundary = clock->boundary;
    saved->origin = clock->origin;
    saved->pass = clock->pass;
    saved->twice = clock->twice;
    saved->draw_order = castleClock.live.draw_order;
    bool ok = castleReload(driver, game, reader);
    if (ok) {
        memset(&castleClock.scratch, 0, sizeof castleClock.scratch);
        *clock = (KiRoofClock){castleClock.live.time.phase, saved->boundary, saved->origin,
                               saved->pass, saved->twice};
        castleClock.live.draw_order = saved->draw_order;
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
    KiBoutClock *live = &castleClock.live;
    if (fight != (t >= KI_SESSION_CPU_START) || ki_desktop.session.bout ||
        ki_desktop.audioEnabled) {
        return false;
    }
    if (!t && !ki_bout_clock_start(live, game, &castleClock.phase, &castleClock.mesh)) {
        return false;
    }
    if (fight && castleClock.reload) {
        if (castleClock.rooftop) {
            if (!rooftopReload(driver, game, reader)) {
                return false;
            }
        } else if ((game->combat.vitals[0].life_q8 < 0x7800 ||
                    (castleClock.stage != KI1_STAGE_CASTLE_INTERIOR && t == 300)) &&
                   !castleReload(driver, game, reader)) {
            return false;
        }
    }
    KiRoofClock *clock = &live->time;
    uint64_t frame = clock->phase.frame;
    uint64_t start = clock->boundary.extra ? clock->boundary.extra : frame;
    if (live->stage == KI1_STAGE_CASTLE_INTERIOR || live->stage == KI1_STAGE_ALTAR) {
        KiCastleBanks *banks = &castleClock.banks;
        banks->motion = ki_stage_motion_maps(live->stage, &banks->motion_count);
        banks->motion_stage = live->stage;
    }
    if (!ki_bout_clock_step(live, &castleClock.scratch, driver, game, record, &castleClock.banks,
                            &castleClock.asset, &castleClock.mesh, sound, context)) {
        return false;
    }
    if (castleClock.rooftop) {
        KiRoofTrial *step = &castleClock.scratch.roof;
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
    KiArcadeAiTrial *trial = &castleClock.scratch.flat.update;
    if (!fight) {
        fprintf(driver->trace, "CASTLE_READY %u %" PRIx64 " %" PRIx64 " %x\n", t, frame,
                castleClock.scratch.flat.ready_gate, driver->rng_state);
    } else {
        if (castleClock.stage == KI1_STAGE_CASTLE_INTERIOR) {
            fprintf(driver->trace, "CASTLE_TIMER %u %" PRIx64 " %" PRIx64 " %x\n", t,
                    castleClock.live.time.phase.timer.earliest,
                    castleClock.live.time.phase.timer.latest,
                    castleClock.live.time.phase.timer.tick);
        }
        fprintf(driver->trace,
                "CASTLE_ACTIVE %u %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %" PRIx64 " %x\n",
                t, frame, trial->engine.entry_cycles, trial->engine.return_cycles,
                trial->next.gate_before, trial->next.gate_after, driver->rng_state);
    }
    return true;
}
