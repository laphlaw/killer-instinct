/* Desktop session, simulation, and presentation orchestration. */
#include "runtime.h"
#include "menu_style.h"
#include "title_break.h"
#include <assert.h>
#include "platform/desktop/game/endurance.h"
#include "core/stages.h"
#ifdef KI_SDL_HOST
#include "platform/desktop/shared/sdl/host.h"
#endif
#include "core/game/game.h"
#include "core/game/demo.h"
#include "runtime/practice.h"
#include "core/render/fighters.h"
#include "core/render/projected_fall.h"
#include "core/render/hud.h"
#include "platform/desktop/game/combo_labels.h"
#include "core/effects/hit_effects.h"
#include "platform/desktop/game/stage.h"
#include "platform/desktop/game/audio.h"
#include "runtime/session.h"
#include "runtime/selection.h"
#include "runtime/movie.h"
#include "runtime/fmv_viewer.h"
#include "runtime/ending.h"
#include "runtime/attract.h"
#include "records_store.h"
#include "runtime/records_ui.h"
#include "runtime/cabinet_ui.h"
#include "system.h"
#include "app_options.h"
#include "crash_diagnostics.h"
#ifdef KI_SDL_HOST
#include "platform/desktop/shared/sdl/settings.h"
#else
#include "platform/desktop/macos/presentation_settings.h"
#endif
#include "runtime/arcade_ai.h"
#include "core/ai/cpu_ai_data.h"
#ifdef KI_CASTLE_CLOCK
#include "castle_clock.h"
#elif defined(KI_CABINET_CLOCK)
#include "cabinet_clock.h"
#endif

#define sim (ki_desktop.game.simulation)

KiDesktopRuntime ki_desktop;

static KiComboLabels enhancedComboLabels;
#ifdef KI_SDL_HOST
bool ki_desktop_enhanced_gameplay(void) {
    return !strcmp(ki_sdl_choice("gameplay"), "enhanced");
}

#define widePreset() (!strcmp(ki_sdl_choice("viewport"), "flat-16:9-poc"))
#define originalGraphics() (!strcmp(ki_sdl_choice("graphics"), "original"))

void ki_desktop_log_presentation(void) {
    ki_sdl_settings_log();
}
#else

void ki_desktop_log_presentation(void) {
    ki_audio_enhanced_attract(ki_desktop_enhanced_gameplay());
    NSDictionary *s = ki_desktop.presentationSettings.selections;
    fprintf(stderr,
            "MAC_PRESENTATION preset=%s music=%s sfx=%s voices=%s graphics=%s fmvs=%s viewport=%s "
            "stages=%s gameplay=%s replacement_playback=%d\n",
            ki_desktop.presentationSettings.preset.UTF8String, [s[@"music"] UTF8String],
            [s[@"sfx"] UTF8String], [s[@"voices"] UTF8String], [s[@"graphics"] UTF8String],
            [s[@"fmvs"] UTF8String], [s[@"viewport"] UTF8String], [s[@"stages"] UTF8String],
            [s[@"gameplay"] UTF8String], ki_desktop.presentationSettings.musicTracks.count != 0);
}

bool ki_desktop_enhanced_gameplay(void) {
    return [ki_desktop.presentationSettings.selections[@"gameplay"] isEqual:@"enhanced"];
}

#define widePreset()                                                                               \
    ([ki_desktop.presentationSettings.selections[@"viewport"] isEqual:@"flat-16:9-poc"])
#define originalGraphics()                                                                         \
    ([ki_desktop.presentationSettings.selections[@"graphics"] isEqual:@"original"])
#endif

static KiArcadeAi attractCpu;
/* Between-bout carry only. Game owns active-bout difficulty; result publication
 * is copied here before Game reset. Original Count/session chronology is open. */
static KiCpuAiDifficultyState arcadeDifficulty;
static bool recordSaveFailure;
static uint16_t recordsBackdrop[320 * 240];
static void captureRecordsBackdrop(KiSessionPhase phase, unsigned ticks);
const char *const ki_desktop_character_names[] = {"TJ Combo", "Fulgore", "Sabrewulf", "Jago",
                                                  "Orchid",   "Thunder", "Glacius",   "Cinder",
                                                  "Riptor",   "Spinal",  "Eyedol"};
static uint16_t pixels[2][320 * 240];
static uint16_t widePixels[KI_WIDE_WIDTH * 240], wideTile[320 * 240];

static unsigned frameIndex, frames;
/* Tick-owned pre-HUD scene for the source Chicago Rooftop live screen. Publishing fewer
 * frames must not skip its owner. It never samples the presentation HUD. */
static uint16_t feedbackScene[320 * 240];
static void advanceStageVisual(void);
static unsigned replayMenuPrevious[2]; /* Cabinet switches survive scene/input reset. */
static KiSelectionBackdrop selectionBackdrop = {.rng = 0x4b494d56};
static KiMovies movies, victoryMovies;
static KiEndings endings;
static KiAttractMedia attractMedia;
static KiTitleBreak titleBreak = {.frame = KI_TITLE_BREAK_FRAMES};
static KiSelection pickerArt;
static KiSelectionBackdrop pickerBackdrop;
static unsigned localPalettes[2] = {0, 1};
static bool checkpointHold; /* A resumed checkpoint waits for the first press. */
static KiComboReplay comboReplay;
static KiGame comboSeed;
static void *comboPractice;
static size_t comboPracticeBytes;
static unsigned comboFrame;

enum { ComboHistorySlots = 12, ComboCheckpointPeriod = 60 };

static struct {
    KiGame game;
    KiComboReplay replay;
    unsigned frame;
} comboHistory[ComboHistorySlots];

static bool localPalettesSelected;

bool ki_desktop_cabinet_demo(void) {
    return ki_desktop.options.sessionEnabled && ki_desktop.session.cabinet &&
           ki_desktop.session.phase == KI_SESSION_ATTRACT_DEMO;
}

enum { TITLE_ARCADE, TITLE_SCORES, TITLE_EXTRAS, TITLE_PRACTICE, TITLE_OPTIONS, TITLE_ROWS };

/* The N64 home title's rows and arrow. Text rows start at y 160. */
enum { TITLE_MENU_X = 88, TITLE_MENU_WIDTH = 144, TITLE_MENU_Y = 157, TITLE_ROW_HEIGHT = 15 };

enum { TITLE_ARROW_X = 95, TITLE_ARROW_INK = 0x029f };

static unsigned titleRow, titleScorePage;
static bool titleScores, titleAfterCredits;

bool ki_desktop_title_active(void) {
    if (ki_desktop.localPicker) {
        return false;
    }
    return ki_desktop.options.sessionEnabled && ki_desktop.session.cabinet_title_menu &&
           ki_desktop.session.phase == KI_SESSION_TITLE;
}

KiDesktopTitleAction ki_desktop_title_command(KiDesktopTitleCommand command, unsigned player) {
    if (titleScores) {
        if (command == KI_TITLE_BACK) {
            titleScores = false;
        }
        if (command == KI_TITLE_LEFT || command == KI_TITLE_RIGHT) {
            unsigned step = command == KI_TITLE_LEFT ? KI_RECORD_TABLE_PAGES - 1 : 1;
            titleScorePage = (titleScorePage + step) % KI_RECORD_TABLE_PAGES;
        }
    } else if (command == KI_TITLE_UP || command == KI_TITLE_DOWN) {
        titleRow = (titleRow + (command == KI_TITLE_UP ? TITLE_ROWS - 1 : 1)) % TITLE_ROWS;
    } else if (command == KI_TITLE_BACK) {
        ki_session_start_attract(&ki_desktop.session);
        titleRow = TITLE_ARCADE;
        ki_desktop.paused = false;
        ki_desktop_render();
    } else if (command == KI_TITLE_SELECT) {
        switch (titleRow) {
        case TITLE_ARCADE:
            ki_desktop.paused = false;
            ki_session_cabinet_input(&ki_desktop.session, 0, 1u << player);
            break;
        case TITLE_SCORES:
            titleScores = true;
            titleScorePage = 0;
            break;
        case TITLE_EXTRAS:
            return KI_TITLE_EXTRAS;
        case TITLE_PRACTICE:
            return KI_TITLE_PRACTICE;
        case TITLE_OPTIONS:
            return KI_TITLE_OPTIONS;
        }
    }
    return KI_TITLE_HANDLED;
}

KiDesktopTitleAction ki_desktop_title_click(double x, double y) {
    if (titleScores || x < TITLE_MENU_X || x >= TITLE_MENU_X + TITLE_MENU_WIDTH ||
        y < TITLE_MENU_Y || y >= TITLE_MENU_Y + TITLE_ROWS * TITLE_ROW_HEIGHT) {
        return KI_TITLE_HANDLED;
    }
    titleRow = (unsigned)(y - TITLE_MENU_Y) / TITLE_ROW_HEIGHT;
    return ki_desktop_title_command(KI_TITLE_SELECT, 0);
}

static void drawTitleMenu(uint16_t *screen) {
    KiSelection *selection = &ki_desktop.selection;
    if (titleScores && ki_desktop.session.records) {
        unsigned tick = ki_records_page_start(titleScorePage);
        ki_records_attract_draw(selection, screen, ki_desktop.session.records, tick + 32);
        ki_selection_text(selection, screen, "LEFT RIGHT PAGE   B BACK", 160, 225, 2, 0);
        return;
    }
    static const char *const rows[TITLE_ROWS] = {
        "ARCADE", "HIGH SCORES", "EXTRAS", "PRACTICE", "OPTIONS",
    };
    assert(ki_cabinet_home_title_draw(screen));
    for (unsigned i = 0; i < TITLE_ROWS; ++i) {
        unsigned y = TITLE_MENU_Y + 3 + i * TITLE_ROW_HEIGHT;
        if (i == titleRow) {
            /* A seven-row arrow, centered on the font like the N64 menus. */
            for (unsigned row = 0; row < 7; ++row) {
                unsigned width = row < 4 ? row + 1 : 7 - row;
                for (unsigned col = 0; col < width; ++col) {
                    screen[(y + row + 1) * 320 + TITLE_ARROW_X + col] = TITLE_ARROW_INK;
                }
            }
        }
        ki_selection_text(selection, screen, rows[i], 160, y, 2, 0);
    }
}

static void syncAudioContexts(void) {
    bool match = !ki_desktop.options.sessionEnabled ||
                 ki_desktop.session.phase == KI_SESSION_READY ||
                 ki_desktop.session.phase == KI_SESSION_FIGHT ||
                 ki_desktop.session.phase == KI_SESSION_RESULT;
    unsigned tick = ki_desktop.options.sessionEnabled ? ki_desktop.session.ticks : sim.tick;
    ki_audio_stage_context(ki_stage_key(), match, tick);
    ki_audio_credits_context(
        ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_CREDITS, tick);
    ki_audio_selection_context(ki_desktop.options.sessionEnabled &&
                                   (ki_desktop.session.phase == KI_SESSION_SELECT ||
                                    ki_desktop.session.phase == KI_SESSION_CONFIRM ||
                                    ki_desktop.session.phase == KI_SESSION_LADDER ||
                                    ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE ||
                                    ki_desktop.session.phase == KI_SESSION_MATCH_LOAD),
                               tick);
}

static bool wideFight(void) {
    if (ki_desktop.localPicker) {
        return false;
    }
    bool scene = !ki_desktop.options.sessionEnabled ||
                 ki_desktop.session.phase == KI_SESSION_READY ||
                 ki_desktop.session.phase == KI_SESSION_FIGHT ||
                 ki_desktop.session.phase == KI_SESSION_RESULT;
    return scene && ki_stage_supports_wide() && widePreset();
}

bool ki_desktop_is_arcade(void) {
    return ki_desktop.options.sessionEnabled && ki_desktop.session.mode == KI_SESSION_ARCADE;
}

bool ki_desktop_cpu_driven(void) {
    return ki_desktop.options.sessionEnabled && ki_desktop.game.combat.cpu_mask != 0;
}

KiArcadeAi *ki_desktop_current_cpu(void) {
    return ki_desktop_cabinet_demo() ? &attractCpu : &ki_desktop.arcadeCpu;
}

static void diagnosticEvent(const char *phase) {
    ki_diagnostics_event(phase, &ki_desktop.game, &ki_desktop.session, ki_desktop.held,
                         ki_desktop.edges, ki_desktop.startRequested, ki_desktop.backRequested,
                         ki_desktop_current_cpu());
}

void ki_desktop_select_stage(unsigned stage) {
    if (ki_diagnostics_directory()) {
        fprintf(stderr, "DIAGNOSTICS stage_select index=%u name=%s\n", stage,
                ki_stage_name_at(stage));
    }
    diagnosticEvent("stage-select");
    ki_stage_select(stage);
}

static unsigned referenceParticleRandom(void *unused) {
    (void)unused;
    if (ki_desktop.options.particleRandomIndex >= ki_desktop.options.particleRandomCount ||
        ki_desktop.options.particleRandomTicks[ki_desktop.options.particleRandomIndex] !=
            sim.tick) {
        fprintf(stderr, "Particle random stream mismatch at tick %u\n", sim.tick);
        exit(2);
    }
    return ki_desktop.options.particleRandomBytes[ki_desktop.options.particleRandomIndex++];
}

static uint64_t tickCost, renderCost, started;
static unsigned maxTickCost, maxRenderCost;

/* Input word: left,right,up,down,LP,MP,HP,LK,MK,HK (bits 0..9). */
unsigned ki_desktop_keyboard(unsigned p) {
    return ki_controls_keyboard(&ki_desktop.controls, p, ki_desktop.keys, KI_DESKTOP_KEY_COUNT);
}

void ki_desktop_clear_input(void) {
    memset(ki_desktop.keys, 0, sizeof(ki_desktop.keys));
    memset(ki_desktop.held, 0, sizeof(ki_desktop.held));
    memset(ki_desktop.previous, 0, sizeof(ki_desktop.previous));
    memset(ki_desktop.edges, 0, sizeof(ki_desktop.edges));
}

void ki_desktop_ensure_cabinet_records(void) {
    static bool loaded;
    if (loaded) {
        return;
    }
    if (ki_desktop.options.cabinet) {
        ki_records_init(&ki_desktop.cabinetRecords);
    }
    if (!ki_desktop.options.recordsFile) {
        ki_desktop.options.recordsFile = ki_records_default_path();
    }
    if (!ki_records_load(&ki_desktop.cabinetRecords, ki_desktop.options.recordsFile)) {
        fprintf(stderr, "MAC_RECORDS load=invalid path=%s\n",
                KI_CPATH(ki_desktop.options.recordsFile));
    }
    if (ki_desktop.options.cabinet) {
        ki_records_fill_combo_defaults(&ki_desktop.cabinetRecords);
    }
    loaded = true;
}

void ki_desktop_ensure_session_media(void) {
    static bool loaded;
    if (loaded) {
        return;
    }
    int movieBytes = 0;
    void *clips = ki_asset_load("/selection-movies.bin", &movieBytes);
    assert(ki_movies_init(&movies, clips, movieBytes));
    void *victories = ki_asset_load("/victory-movies.bin", &movieBytes);
    assert(ki_movies_victory_init(&victoryMovies, victories, movieBytes));
    ki_desktop.session.eyedol_victory_available =
        ki_movies_has_victory(&victoryMovies, KI_CHARACTER_EYEDOL);
    void *attractData = ki_asset_load("/attract-movies.bin", &movieBytes);
    assert(ki_attract_media_init(&attractMedia, attractData, movieBytes));
    void *recordData = ki_asset_load("/records-attract.bin", &movieBytes);
    assert(ki_records_attract_init(recordData, movieBytes));
    free(recordData);
    void *titleData = ki_asset_load("/cabinet-title.bin", &movieBytes);
    assert(ki_cabinet_title_init(titleData, movieBytes));
    free(titleData);
    void *endingData = ki_asset_load("/ending-movies.bin", &movieBytes);
    assert(ki_endings_init(&endings, endingData, movieBytes));
    loaded = true;
}

bool ki_desktop_fmv_has_eyedol_ending(void) {
    const KiEndingSceneInfo *first = ki_ending_scene(KI_CHARACTER_EYEDOL, 0);
    KiMovieClipInfo info;
    return first &&
           ki_endings_clip_info(endings.data, endings.bytes, endings.bytes, first->asset, &info);
}

bool ki_desktop_fmv_draw(unsigned clip, unsigned character, unsigned tick, uint16_t *screen) {
    KiSelection *selection = &ki_desktop.selection;
    switch (clip) {
    case EXTRA_STORY:
    case EXTRA_OPENING: {
        const bool story = clip == EXTRA_STORY;
        if (story) {
            tick = ki_fmv_story_tick(character, tick);
        }
        if (!ki_attract_arcade_draw(&attractMedia, story, tick, screen)) {
            return false;
        }
        ki_attract_home_overlay(selection, screen, story, tick);
        return true;
    }
    case EXTRA_VERSUS:
        if (!ki_movies_draw_one(&movies, character, 0, tick, screen)) {
            return false;
        }
        for (unsigned y = 0; y < 240; ++y) {
            uint16_t *line = screen + y * 320;
            memmove(line + 80, line, 160 * sizeof *line);
            memset(line, 0, 80 * sizeof *line);
            memset(line + 240, 0, 80 * sizeof *line);
        }
        return true;
    case EXTRA_VICTORY:
        return ki_movies_victory_draw(&victoryMovies, character, tick, screen);
    case EXTRA_ENDING:
        return ki_endings_draw(&endings, selection, character, tick, screen);
    case EXTRA_BOSS_1:
    case EXTRA_BOSS_2:
        return ki_boss_draw(&endings, selection, clip == EXTRA_BOSS_2, tick, screen);
    case EXTRA_CREDITS:
        return ki_credits_draw(&endings, selection, tick, screen);
    }
    return false;
}

void ki_desktop_fmv_audio(unsigned clip, unsigned character, unsigned tick) {
    const unsigned now = ki_desktop.session.ticks + tick;
    switch (clip) {
    case EXTRA_STORY:
    case EXTRA_OPENING: {
        const bool story = clip == EXTRA_STORY;
        if (story) {
            tick = ki_fmv_story_tick(character, tick);
        }
        ki_attract_arcade_events(&attractMedia, story, tick, now, ki_audio_event, NULL);
        break;
    }
    case EXTRA_VICTORY:
        ki_movies_victory_events(&victoryMovies, character, tick, now, 0, ki_audio_event, NULL);
        break;
    case EXTRA_ENDING:
        ki_endings_events(&endings, character, tick, now, ki_audio_event, NULL);
        break;
    case EXTRA_BOSS_1:
    case EXTRA_BOSS_2:
        ki_boss_events(&endings, clip == EXTRA_BOSS_2, tick, now, ki_audio_event, NULL);
        break;
    case EXTRA_CREDITS:
        ki_credits_events(tick, now, ki_audio_event, NULL);
        break;
    }
    ki_audio_tick();
}

void ki_desktop_fmv_stop_sound(void) {
    const KiSoundEvent stop = {.direct = 1, .source = 0x8802bdd8};
    ki_audio_event(NULL, &stop);
    ki_audio_stop_preview();
    ki_audio_flush();
}

static void openCpuTrace(void) {
    if (ki_desktop.options.aiTrace) {
        return;
    }
#ifdef KI_SDL_HOST
    if (ki_diagnostics_directory()) {
        ki_desktop.options.aiTrace = ki_diagnostics_ai_log();
        if (ki_desktop.options.aiTrace) {
            return;
        }
    }
    ki_desktop.options.aiTracePath = ki_sdl_data_path("original-ai.log");
    ki_desktop.options.aiTrace = fopen(ki_desktop.options.aiTracePath, "a");
#else
    if (ki_diagnostics_directory()) {
        ki_desktop.options.aiTrace = ki_diagnostics_ai_log();
        if (ki_desktop.options.aiTrace) {
            ki_desktop.options.aiTracePath =
                [ki_diagnostics_directory() stringByAppendingPathComponent:@"ai.log"];
            return;
        }
    }
    NSString *logs = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Logs"];
    [[NSFileManager defaultManager] createDirectoryAtPath:logs
                              withIntermediateDirectories:YES
                                               attributes:nil
                                                    error:nil];
    ki_desktop.options.aiTracePath =
        [logs stringByAppendingPathComponent:@"Killer-Instinct-original-ai.log"];
    ki_desktop.options.aiTrace =
        fopen(ki_desktop.options.aiTracePath.fileSystemRepresentation, "a");
#endif
    if (!ki_desktop.options.aiTrace) {
        perror("original AI trace; using stderr");
        ki_desktop.options.aiTrace = stderr;
    }
}

static uint8_t hud74Row[256];
static bool hud74Available;

static bool readHud74(void *context, uint32_t address, uint64_t *value) {
    (void)context;
    if (!hud74Available || !value || address < 0x88094b00u || address > 0x88094bf8u ||
        (address & 7u)) {
        return false;
    }
    unsigned offset = address - 0x88094b00u;
    uint64_t word = 0;
    /* hud.bin stores original little-endian halfwords in big-endian order. */
    for (unsigned i = 0; i < 8; ++i) {
        word |= (uint64_t)hud74Row[(offset + i) ^ 1u] << (i * 8);
    }
    *value = word;
    return true;
}

static void loadHud74(void) {
    if (hud74Available) {
        return;
    }
    int size = 0;
    uint8_t *art = ki_asset_load("/hud.bin", &size);
    if (art && size >= 272 && !memcmp(art, "KIHU", 4) && art[4] == 0 && art[5] == 0 &&
        art[6] == 0 && art[7] == 2 &&
        (((uint32_t)art[12] << 24) | ((uint32_t)art[13] << 16) | ((uint32_t)art[14] << 8) |
         art[15]) == (uint32_t)size) {
        memcpy(hud74Row, art + 16, sizeof hud74Row);
        hud74Available = true;
    }
    free(art);
}

void ki_desktop_begin_arcade_run(void) {
    openCpuTrace();
    const bool scripted =
        ki_desktop.options.replay || ki_desktop.options.headless || ki_desktop.options.windowTest;
    uint32_t seed = scripted ? 0 : ki_desktop.session.rng;
#ifdef KI_CASTLE_CLOCK
    if (castleClock.active) {
        seed = castleClock.seed;
    }
#endif
    ki_arcade_ai_new_seeded_run(&ki_desktop.arcadeCpu, seed, ki_desktop.options.aiTrace);
    arcadeDifficulty = (KiCpuAiDifficultyState){0};
}

static void stopArcadeDifficulty(KiCpuAiDifficultyResult result) {
    ki_desktop.arcadeCpu.stopped = true;
    ki_desktop.arcadeCpu.stop_reason = "arcade_difficulty";
    ki_desktop.arcadeCpu.source_pc = result.source_address;
    ki_desktop.arcadeCpu.read_address = result.read_address;
    ki_desktop.paused = true;
    fprintf(ki_desktop.options.aiTrace,
            "ARCADE_AI STOP reason=arcade_difficulty "
            "source=%08x read=%08x no_fallback\n",
            result.source_address, result.read_address);
    fflush(ki_desktop.options.aiTrace);
}

static void beginArcadeFight(void) {
    ki_desktop.game.combat.easy_combo_breakers |= ki_desktop.session.breaker_ports == 3;
    unsigned human_side = ki_session_fight_side(&ki_desktop.session, 0);
    uint8_t progression = (uint8_t)ki_desktop.session.bout;
    uint8_t cpu_flags[2] = {human_side ? 16 : 0, human_side ? 0 : 16};
    ki_desktop.game.combat.cpu_breaker_frequency = ki_desktop.arcadeBreakerFrequency;
    ki_desktop.game.cpu_ai_globals.difficulty = arcadeDifficulty;
    /* Original002AC warm clear includes8578 but excludes DC2C/E and RNG. */
    ki_desktop.game.cpu_ai_globals.difficulty.special_actor = 0;
    KiCpuAiDifficultyContext context = {.state = &ki_desktop.game.cpu_ai_globals.difficulty,
                                        .progression_low = &progression,
                                        .operator_low = &ki_desktop.arcadeDifficultySetting,
                                        .cpu_p1 = &cpu_flags[0],
                                        .cpu_p2 = &cpu_flags[1],
                                        .read_byte = ki_cpu_ai_data_read_byte};
    KiCpuAiDifficultyResult result = ki_cpu_ai_difficulty_derive(&context);
    if (result.status != KI_CPU_AI_DIFFICULTY_INITIALIZER_REQUIRED) {
        stopArcadeDifficulty(result);
        return;
    }

    loadHud74();
#ifdef KI_CABINET_CLOCK
    cabinetClock.active = cabinetClock.pending && !ki_desktop.session.bout &&
                          ki_desktop.session.speed_ports == (cabinetClock.fast ? 3 : 0) &&
                          !ki_desktop.session.breaker_ports &&
                          ki_desktop.session.characters[0] == KI_CHARACTER_COMBO &&
                          ki_desktop.session.characters[1] == cabinetClock.opponent &&
                          ki_desktop.game.simulation.stage == cabinetClock.stage;
    cabinetClock.pending = false;
    if (cabinetClock.active) {
        ki_desktop.arcadeCpu.rng_state = cabinetClock.seed;
        fprintf(ki_desktop.options.aiTrace, "ARCADE_AI CLOCK source=CABINET seed=%08x\n",
                cabinetClock.seed);
    }
#endif
    KiArcadeAiBout bout = {.human_character = ki_desktop.session.characters[0],
                           .cpu_character = ki_desktop.session.characters[1],
                           .stage = ki_desktop.game.simulation.stage,
                           .difficulty = ki_desktop.game.cpu_ai_globals.difficulty};
    ki_desktop.paused =
        !ki_arcade_ai_begin_selected_bout(&ki_desktop.arcadeCpu, &ki_desktop.game, &bout, readHud74,
                                          NULL, ki_desktop.session.speed_ports);
#ifdef KI_CASTLE_CLOCK
    if (castleClock.active) {
        if (castleClock.stage != KI1_STAGE_CASTLE_INTERIOR) {
            fprintf(ki_desktop.options.aiTrace,
                    "ARCADE_AI CLOCK_OVERRIDE source=PAIRED_SELECTION stage=%u cpu=%u\n",
                    castleClock.stage, castleClock.cpu);
        } else {
            fprintf(ki_desktop.options.aiTrace,
                    "ARCADE_AI CLOCK_OVERRIDE source=CASTLE_SELECTION\n");
        }
        fprintf(ki_desktop.options.aiTrace, "CASTLE_LADDER");
        for (unsigned i = 0; i < KI_SESSION_LADDER_BOUTS; ++i) {
            fprintf(ki_desktop.options.aiTrace, " %u", ki_desktop.session.opponents[i]);
        }
        fprintf(ki_desktop.options.aiTrace, "\n");
    }
#endif
    arcadeDifficulty = ki_desktop.game.cpu_ai_globals.difficulty;
    fprintf(ki_desktop.options.aiTrace,
            "ARCADE_AI ARCADE_BOUT progression=%u "
            "operator=%u level=%u adjustment=%02x special=%08x stage=%u human=%u cpu=%u "
            "progression_phase=NATIVE_SESSION_MODEL no_custom_cpu\n",
            progression, ki_desktop.arcadeDifficultySetting, arcadeDifficulty.effective_level,
            arcadeDifficulty.adjustment, arcadeDifficulty.special_actor,
            ki_desktop.game.simulation.stage, ki_desktop.session.characters[0],
            ki_desktop.session.characters[1]);
    fflush(ki_desktop.options.aiTrace);
}

static void finishArcadeFight(void) {
    uint8_t progression = (uint8_t)ki_desktop.session.bout;
    unsigned sourceResult = ki_session_result_a1(&ki_desktop.session, &ki_desktop.game.combat);
    ki_desktop.arcadeCpu.previous_result = sourceResult;
    KiCpuAiDifficultyResult result = ki_cpu_ai_difficulty_adjust_slots(
        &ki_desktop.game.cpu_ai_globals.difficulty, progression, ki_desktop.game.combat.cpu_mask,
        sourceResult);
    if (result.status != KI_CPU_AI_DIFFICULTY_RESET_REQUIRED) {
        stopArcadeDifficulty(result);
        return;
    }
    arcadeDifficulty = ki_desktop.game.cpu_ai_globals.difficulty;
    fprintf(ki_desktop.options.aiTrace,
            "ARCADE_AI ARCADE_RESULT progression=%u "
            "winner=%u source_A1=%u adjustment=%02x mapping=%s applied_once=FIGHT_TO_RESULT\n",
            progression, ki_desktop.session.winner, sourceResult, arcadeDifficulty.adjustment,
            ki_desktop.session.winner < 2 ? "WINNER_MEANING"
            : sourceResult                ? "FIRST_RESULT_OWNER"
                                          : "DRAW");
    fflush(ki_desktop.options.aiTrace);
}

static void applyFighterPalettes(const unsigned palettes[2]) {
    for (unsigned p = 0; p < 2; ++p) {
        unsigned fighter = ki_desktop.options.selectedCharacters[p];
        uint16_t colors[128], gradient[32];
        ki_selection_palette(&ki_desktop.selection, fighter, palettes[p], colors, gradient);
        ki_fighters_palette(p, colors, gradient);
        ki_desktop.game.combat.commands[p].body_palette =
            ki_selection_palette_id(&ki_desktop.selection, fighter, palettes[p]);
    }
}

/* A settled camera skips the stage's opening move, which starts a KI2 stage from
 * a different angle each time. */
static void reset_scene(bool clear, bool settled_camera, bool keep_music) {
    titleBreak.frame = KI_TITLE_BREAK_FRAMES;
    checkpointHold = false;
    diagnosticEvent("reset-begin");
    ki_stage_reset_scene(&ki_desktop.game, ki_desktop.options.selectedCharacters[0],
                         ki_desktop.options.selectedCharacters[1],
                         ki_desktop.options.sessionEnabled
                             ? ki_session_cpu_mask(&ki_desktop.session)
                             : ki_desktop.options.labCpuMask,
                         ki_hit_effects_bank(), settled_camera);
    ki_desktop.game.combat.easy_combo_breakers = ki_desktop.easyComboBreakers;
    ki_desktop.game.combat.bug_fixes = ki_desktop.bugFixes;
    if (ki_desktop.options.sessionEnabled) {
        ki_game_arcade_clock_update_hud(&ki_desktop.game);
    }
    ki_fighters_present(&ki_desktop.game);
    if (!ki_desktop.options.sessionEnabled && localPalettesSelected) {
        applyFighterPalettes(localPalettes);
    }
    if (ki_desktop.practice.active) {
        ki_desktop.practice.combo_result_count = 0;
        ki_practice_reset_clock(&ki_desktop.practice, &ki_desktop.game);
        if (ki_desktop.practice.health_life_q8 || ki_desktop.practice.health_second_bar) {
            ki_practice_apply_health(&ki_desktop.practice, &ki_desktop.game);
        } else { /* The first fight: none has been chosen. */
            ki_practice_remember_health(&ki_desktop.practice, &ki_desktop.game);
        }
    }
    if (clear) {
        ki_desktop_clear_input();
    }
    memset(pixels, 0, sizeof(pixels));
    memset(feedbackScene, 0, sizeof feedbackScene);
    frameIndex = 0;
    syncAudioContexts();
    /* Manual Practice resets keep playback. Original2ba50 gates cabinet demo commands. */
    if (!keep_music && !ki_desktop_cabinet_demo()) {
        if (ki_desktop.options.sessionEnabled &&
            (ki_desktop.session.phase == KI_SESSION_READY ||
             ki_desktop.session.phase == KI_SESSION_ATTRACT_DEMO)) {
            ki_audio_stage_music(ki_stage_music(), ki_desktop.session.ticks);
        } else {
            ki_audio_reset(ki_stage_music(), ki_desktop.options.sessionEnabled);
        }
    }
    syncAudioContexts();
    if (ki_stage_is_ki2_projected()) {
        advanceStageVisual();
    }
}

void ki_desktop_reset_scene(bool clear) {
    reset_scene(clear, false, false);
}

void ki_desktop_set_practice_health(KiPracticeHealth health,
                                    const unsigned percent[KI_P2_LIFE_BARS]) {
    if (!ki_practice_dummy_fighting(&ki_desktop.game)) {
        reset_scene(true, true, true);
    }
    ki_practice_set_dummy_health(&ki_desktop.game, health, percent);
    ki_practice_remember_health(&ki_desktop.practice, &ki_desktop.game);
    /* As after a reset, Player 2's low-life cue may play again. */
    ki_desktop.game.combat.announcer.music_flags &= ~(1u << 1);
}

void ki_desktop_reset(void) {
    ki_desktop_reset_scene(true);
}

const KiComboReplay *ki_desktop_combo_replay(void) {
    return comboReplay.challenge ? &comboReplay : NULL;
}

static void resetComboAudio(void) {
    if (ki_desktop.audioEnabled) {
        syncAudioContexts();
        ki_audio_reset(ki_stage_music(), false);
        syncAudioContexts();
    }
}

void ki_desktop_combo_restart(bool watching) {
    const KiComboChallenge *challenge = comboReplay.challenge;
    ki_desktop.game = comboSeed;
    ki_combo_replay_reset(&comboReplay, &ki_desktop.game, challenge, watching, watching, 196);
    for (unsigned i = 0; i < ComboHistorySlots; ++i) {
        comboHistory[i].frame = 0;
    }
    comboFrame = 0;
    ki_desktop.paused = false;
    ki_desktop_clear_menu_input();
    resetComboAudio();
    ki_desktop_render();
    if (!watching) {
        fprintf(stderr, "COMBO_TRY stage=%u tick=%u\n", sim.stage, sim.tick);
    }
}

bool ki_desktop_combo_watch(unsigned row) {
    KiGame *game = &ki_desktop.game;
    const KiComboChallenge *challenge = &ki_combo_challenges[row];
    const int stage = ki_stage_index_original(challenge->stage);
    if (stage < 0) {
        return false;
    }
    comboPracticeBytes = ki_stage_save(game, NULL, 0);
    if (!comboPracticeBytes) {
        return false;
    }
    comboPractice = malloc(comboPracticeBytes);
    if (!comboPractice ||
        ki_stage_save(game, comboPractice, comboPracticeBytes) != comboPracticeBytes) {
        free(comboPractice);
        comboPractice = NULL;
        return false;
    }
    ki_stage_select(stage);
    memset(game, 0, sizeof *game);
    ki_stage_reset(game, challenge->fighters[0], challenge->fighters[1], 0, ki_hit_effects_bank());
    if (challenge->fighters[0] == challenge->fighters[1]) {
        uint16_t colors[128], gradient[32];
        ki_selection_palette(&ki_desktop.selection, challenge->fighters[1], 1, colors, gradient);
        ki_fighters_palette(1, colors, gradient);
    } else {
        ki_fighters_palette(1, NULL, NULL);
    }
    ki_fighters_palette(0, NULL, NULL);
    comboSeed = *game;
    comboReplay.challenge = challenge;
    ki_audio_end_pause_cue();
    ki_desktop_combo_restart(true);
    fprintf(stderr, "COMBO_WATCH route=%u stage=%u target=%u\n", row, challenge->stage,
            challenge->hits);
    return true;
}

void ki_desktop_combo_back(void) {
    KiGame *game = &ki_desktop.game;
    const bool restored = ki_stage_load(game, comboPractice, comboPracticeBytes);
    assert(restored);
    free(comboPractice);
    comboPractice = NULL;
    comboReplay = (KiComboReplay){0};
    ki_desktop_clear_menu_input();
    if (localPalettesSelected) {
        applyFighterPalettes(localPalettes);
    } else {
        ki_fighters_palette(0, NULL, NULL);
        ki_fighters_palette(1, NULL, NULL);
    }
    resetComboAudio();
    ki_desktop_render();
    fprintf(stderr, "COMBO_BACK stage=%u tick=%u\n", sim.stage, sim.tick);
}

static unsigned comboBest(unsigned fighter, KiComboKind kind, unsigned hits) {
#ifdef KI_SDL_HOST
    static uint8_t highs[KI_COMBO_KIND_COUNT][KI_CHARACTER_COUNT];
    static bool loaded[KI_COMBO_KIND_COUNT][KI_CHARACTER_COUNT];
    uint8_t *best = &highs[kind][fighter];
    bool *isLoaded = &loaded[kind][fighter];
    if (*isLoaded && hits <= *best) {
        return *best;
    }
    char name[32];
    snprintf(name, sizeof name, "practice-%s-%u", kind == KI_COMBO_KILLER ? "killer" : "ultra",
             fighter);
    const char *path = ki_sdl_data_path(name);
    if (!*isLoaded) {
        size_t bytes;
        uint8_t saved;
        if (ki_sdl_read(path, &saved, sizeof saved, &bytes) && bytes == sizeof saved &&
            saved < 99) {
            *best = saved;
        }
        *isLoaded = true;
    }
    if (hits > *best) {
        const uint8_t value = hits;
        if (ki_sdl_write(path, &value, sizeof value)) {
            *best = value;
        }
    }
    return *best;
#else
    NSString *key =
        [NSString stringWithFormat:@"PracticeComboBest%@.%u",
                                   kind == KI_COMBO_KILLER ? @"Killer" : @"Ultra", fighter];
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    const NSInteger best = [defaults integerForKey:key];
    if (hits && best < (NSInteger)hits) {
        [defaults setInteger:hits forKey:key];
        return hits;
    }
    return best > 0 && best < 99 ? (unsigned)best : 0;
#endif
}

static void loadBugFixes(void) {
    ki_desktop.bugFixes = KI_BUG_FIX_MASK;
#ifdef KI_SDL_HOST
    uint8_t value = 0;
    size_t size;
    if (ki_sdl_read(ki_sdl_data_path("bug-fixes"), &value, sizeof value, &size) &&
        size == sizeof value) {
        ki_desktop.bugFixes = value & KI_BUG_FIX_MASK;
    }
#else
    NSUserDefaults *defaults = NSUserDefaults.standardUserDefaults;
    if ([defaults objectForKey:@"BugFixes"]) {
        ki_desktop.bugFixes = [defaults integerForKey:@"BugFixes"] & KI_BUG_FIX_MASK;
    }
#endif
}

void ki_desktop_toggle_bug_fix(uint8_t flag) {
    ki_desktop.bugFixes ^= flag;
    ki_desktop.game.combat.bug_fixes = ki_desktop.bugFixes;
#ifdef KI_SDL_HOST
    if (!ki_sdl_write(ki_sdl_data_path("bug-fixes"), &ki_desktop.bugFixes,
                      sizeof ki_desktop.bugFixes)) {
        fprintf(stderr, "Cannot save Bug Fixes settings\n");
    }
#else
    [NSUserDefaults.standardUserDefaults setInteger:ki_desktop.bugFixes forKey:@"BugFixes"];
#endif
}

bool ki_desktop_combo_completed(const KiComboChallenge *challenge) {
    return comboBest(challenge->fighters[challenge->seat], challenge->kind, 0) >= challenge->hits;
}

static void comboRecordPractice(unsigned fighter, KiComboKind kind, unsigned hits) {
    for (unsigned i = 0; i < KI_COMBO_CHALLENGE_COUNT; ++i) {
        const KiComboChallenge *challenge = &ki_combo_challenges[i];
        if (challenge->fighters[challenge->seat] == fighter && challenge->kind == kind &&
            hits >= challenge->hits) {
            comboBest(fighter, kind, hits);
            return;
        }
    }
}

static void comboSound(void *context, const KiSoundEvent *event) {
    (void)context;
    ki_audio_event(NULL, event);
    if (event->direct && event->source == 0x8800b760 && event->value == 5354) {
        comboReplay.voice_ticks = ki_audio_ultra_voice_ticks();
    }
}

static void comboTick(bool seeking) {
    if (comboReplay.complete || comboReplay.failed) {
        return;
    }
    const bool setup = comboReplay.setup, result = comboReplay.result;
    const KiTickInput input = {.held = {ki_desktop.held[0]}, .pressed = {ki_desktop.edges[0]}};
    const bool audio = !seeking && ki_desktop.audioEnabled;
    const bool stepped = ki_combo_replay_step(&comboReplay, &ki_desktop.game, ki_hit_effects_bank(),
                                              input, audio ? comboSound : NULL, NULL);
    assert(stepped);
    ++comboFrame;
    ki_desktop.edges[0] = ki_desktop.edges[1] = 0;
    if (!seeking) {
        advanceStageVisual();
        if (setup != comboReplay.setup) {
            resetComboAudio();
        }
        if (!result && comboReplay.result) {
            const KiComboChallenge *challenge = comboReplay.challenge;
            const unsigned hits = ki_desktop.game.combat.announcer.count[challenge->seat];
            if (!comboReplay.watching) {
                comboRecordPractice(challenge->fighters[challenge->seat], challenge->kind, hits);
            }
            fprintf(stderr, "COMBO_RESULT hits=%u watching=%u frame=%u\n", hits,
                    comboReplay.watching, comboFrame);
        }
        if (audio) {
            ki_audio_tick();
        }
    }
    if (comboReplay.watching && comboFrame % ComboCheckpointPeriod == 0) {
        const unsigned i = comboFrame / ComboCheckpointPeriod % ComboHistorySlots;
        comboHistory[i].game = ki_desktop.game;
        comboHistory[i].replay = comboReplay;
        comboHistory[i].frame = comboFrame;
    }
}

void ki_desktop_combo_seek(int direction) {
    if (direction > 0) {
        comboTick(true);
    } else if (comboFrame) {
        const unsigned target = comboFrame - 1;
        unsigned best = ComboHistorySlots;
        for (unsigned i = 0; i < ComboHistorySlots; ++i) {
            if (comboHistory[i].frame && comboHistory[i].frame <= target &&
                (best == ComboHistorySlots || comboHistory[i].frame > comboHistory[best].frame)) {
                best = i;
            }
        }
        if (best == ComboHistorySlots) {
            ki_desktop.game = comboSeed;
            ki_combo_replay_reset(&comboReplay, &ki_desktop.game, comboReplay.challenge, true, true,
                                  196);
            comboFrame = 0;
        } else {
            ki_desktop.game = comboHistory[best].game;
            comboReplay = comboHistory[best].replay;
            comboFrame = comboHistory[best].frame;
        }
        while (comboFrame < target && !comboReplay.complete && !comboReplay.failed) {
            comboTick(true);
        }
    }
    ki_desktop_render();
    fprintf(stderr, "COMBO_STEP direction=%d frame=%u\n", direction, comboFrame);
}

void ki_desktop_reset_from_input(void) {
    if (comboReplay.challenge) {
        ki_desktop_combo_restart(comboReplay.watching);
        return;
    }
    reset_scene(true, ki_desktop.practice.active, ki_desktop.practice.active);
}

static bool practiceSkipsUltraVictory(void) {
    return ki_practice_skips_ultra_victory(&ki_desktop.practice, &ki_desktop.game);
}

static void refillPracticeInPlace(bool skipPose) {
    ki_practice_keep_combo_result(&ki_desktop.practice, &ki_desktop.game.combat.announcer,
                                  ki_desktop.game.hud.tick);
    KiGame fresh;
    bool initialized = ki_game_reset_players(&fresh, ki_desktop.practice.fighters[0],
                                             ki_desktop.practice.fighters[1], 0);
    assert(initialized);
    const KiVitalState player = ki_desktop.game.combat.vitals[0];
    const KiHudPlayer playerHud = ki_desktop.game.hud.players[0];
    /* Drop old combo history without turning held controls into new presses. */
    memcpy(fresh.combat.input.held, ki_desktop.game.combat.input.held,
           sizeof fresh.combat.input.held);
    fresh.combat.easy_combo_breakers = ki_desktop.easyComboBreakers;
    fresh.combat.bug_fixes = ki_desktop.bugFixes;
    ki_desktop.game.combat = fresh.combat;
    memcpy(ki_desktop.game.animation, fresh.animation, sizeof ki_desktop.game.animation);
    memset(&ki_desktop.game.cpu_ai_state.reserved[8], 0, 4);
    memcpy(ki_desktop.game.hud.players, fresh.hud.players, sizeof ki_desktop.game.hud.players);
    if (player.life_q8 && !player.defeated) {
        ki_desktop.game.combat.vitals[0].life_q8 = player.life_q8;
        ki_desktop.game.combat.vitals[0].second_bar = player.second_bar;
        ki_desktop.game.combat.vitals[0].score = player.score;
        ki_desktop.game.hud.players[0] = playerHud;
        ki_desktop.game.hud.players[0].danger_tip = ki_desktop.game.hud.players[0].flash_tip = 0;
    }

    /* Leave the arena and camera live while clearing the KO and winner poses. */
    sim.freeze_actors = false;
    sim.body_push_disabled = sim.stage_fall_eligible = 0;
    for (unsigned p = 0; p < 2; ++p) {
        KiFighter *fighter = &sim.fighters[p];
        const KiFighter old = *fighter;
        *fighter = fresh.simulation.fighters[p];
        fighter->x_q8 = old.x_q8;
        fighter->depth_q8 = old.depth_q8;
        fighter->ground_q8 = old.ground_q8;
        fighter->facing = old.facing;
        const int32_t floor = ki_simulation_ground(&sim, p);
        fighter->elevation_q8 = old.elevation_q8 < floor ? floor : old.elevation_q8;
        fighter->shadow_height_q8 = fighter->elevation_q8 - floor;
        fighter->airborne = fighter->shadow_height_q8 > 0;
    }
    ki_simulation_project(&sim);
    memcpy(sim.prior_fighters, sim.fighters, sizeof sim.prior_fighters);

    ki_effects_reset(&ki_desktop.game.effects);
    ki_combat_orbit_bootstrap(&ki_desktop.game.combat, &ki_desktop.game.effects, &sim);
    ki_effects_cinder_bootstrap(&ki_desktop.game.effects, &sim);
    if (localPalettesSelected) {
        applyFighterPalettes(localPalettes);
    }
    ki_game_arcade_clock_match_setup(&ki_desktop.game);
    ki_practice_apply_health(&ki_desktop.practice, &ki_desktop.game);
    if (ki_desktop.audioEnabled && (!skipPose || !ki_practice_ultra_ready(&ki_desktop.practice))) {
        ki_audio_stage_music(ki_stage_music(), sim.tick);
    }
}

static void initDesktopSession(unsigned p1, unsigned p2) {
    ki_session_init(&ki_desktop.session, p1, p2);
    ki_desktop.session.cabinet_two_credits = ki_desktop.options.cabinetPrice == 2;
#ifdef KI_CASTLE_CLOCK
    castleSession();
#elif defined(KI_CABINET_CLOCK)
    cabinetClock = (CabinetClock){0};
#endif
    ki_desktop.session.eyedol_victory_available =
        ki_movies_has_victory(&victoryMovies, KI_CHARACTER_EYEDOL);
    if (ki_desktop.options.cabinetFree) {
        ki_desktop.session.cabinet_freeplay = true;
    } else if (!ki_desktop.options.replay && !ki_desktop.options.headless &&
               !ki_desktop.options.windowTest && !ki_desktop.options.cabinetPrice) {
        ki_desktop.session.cabinet_freeplay = true;
        uint32_t seed = ki_desktop_random_seed();
        if (seed) {
            ki_desktop.session.rng = seed;
        }
    }
}

void ki_desktop_restart_arcade(void) {
    unsigned credits = ki_desktop.session.credits;
    bool cabinet = ki_desktop.session.cabinet;
    initDesktopSession(ki_desktop.options.selectedCharacters[0], KI_CHARACTER_FULGORE);
    ki_desktop.session.records = &ki_desktop.cabinetRecords;
    ki_desktop.session.cabinet = cabinet;
    ki_desktop.session.credits = credits;
    if (cabinet) {
        ki_session_start_attract(&ki_desktop.session);
    }
    ki_desktop_begin_arcade_run();
    ki_desktop.options.selectedCharacters[0] = ki_desktop.session.characters[0];
    ki_desktop.options.selectedCharacters[1] = ki_desktop.session.characters[1];
    ki_desktop.startRequested = ki_desktop.backRequested = false;
    ki_desktop.paused = false;
    ki_desktop_reset();
}

void ki_desktop_return_to_arcade(KiSessionPhase destination) {
    (void)destination;
    ki_desktop_restart_arcade();
}

void ki_desktop_request_session_start(unsigned player) {
    unsigned start = 1u << player;
    if (ki_desktop.session.cabinet || ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE ||
        ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE ||
        (ki_desktop.session.mode == KI_SESSION_VERSUS &&
         ki_desktop.session.phase == KI_SESSION_SELECT) ||
        ki_session_can_join(&ki_desktop.session, ki_desktop.session.input_player, start)) {
        ki_session_cabinet_input(&ki_desktop.session, 0, start);
    } else {
        ki_desktop.startRequested = true;
    }
}

static void updatePickerArt(void) {
    ki_selection_feedback(&pickerArt, ki_desktop.pickerSession.palettes,
                          ki_desktop.pickerSession.confirmed);
    ki_selection_step(&pickerArt, &ki_desktop.pickerSession);
}

void ki_desktop_begin_local_picker(LocalPicker picker) {
    const unsigned *fighters = ki_desktop.practice.active ? ki_desktop.practice.fighters
                                                          : ki_desktop.options.selectedCharacters;
    ki_session_init(&ki_desktop.pickerSession, fighters[0], fighters[1]);
    ki_desktop.pickerSession.mode = KI_SESSION_VERSUS;
    ki_desktop.pickerSession.rng = ki_desktop_random_seed() ?: ki_desktop.pickerSession.rng;
    if (ki_desktop.options.sessionEnabled) {
        memcpy(ki_desktop.pickerSession.palettes, ki_desktop.session.palettes,
               sizeof ki_desktop.session.palettes);
    } else if (localPalettesSelected) {
        memcpy(ki_desktop.pickerSession.palettes, localPalettes, sizeof localPalettes);
    }
    pickerArt = ki_desktop.selection;
    pickerBackdrop = selectionBackdrop;
    ki_desktop.localPicker = picker;
    updatePickerArt();
    if (ki_desktop.audioEnabled) {
        ki_audio_stage_context(ki_stage_key(), false, 0);
        ki_audio_credits_context(false, 0);
        ki_audio_selection_context(true, 0);
        KiSoundEvent cue = {.source = 0x88022e6c, .value = 9, .direct = 1};
        ki_audio_event(NULL, &cue);
    }
}

void ki_desktop_finish_local_picker(bool confirmed) {
    LocalPicker picker = ki_desktop.localPicker;
    ki_desktop.localPicker = LocalPickerClosed;
    ki_desktop_clear_menu_input();
    if (!confirmed) {
        if (ki_desktop.audioEnabled) {
            syncAudioContexts();
            if (!ki_desktop.options.sessionEnabled ||
                ki_desktop.session.phase == KI_SESSION_READY ||
                ki_desktop.session.phase == KI_SESSION_FIGHT ||
                ki_desktop.session.phase == KI_SESSION_RESULT) {
                ki_audio_stage_music(ki_stage_music(), ki_desktop.options.sessionEnabled
                                                           ? ki_desktop.session.ticks
                                                           : sim.tick);
            }
        }
        return;
    }

    for (unsigned p = 0; p < 2; ++p) {
        ki_desktop.options.selectedCharacters[p] = ki_desktop.pickerSession.characters[p];
        if (picker == LocalPickerPractice) {
            ki_practice_select(&ki_desktop.practice, p, ki_desktop.pickerSession.characters[p]);
        }
        localPalettes[p] = ki_desktop.pickerSession.palettes[p];
    }
    if (picker == LocalPickerPractice) {
        ki_desktop.practice.active = true;
        ki_desktop.options.sessionEnabled = false;
        ki_desktop.options.cabinet = ki_desktop.session.cabinet = false;
        ki_desktop.options.demo = false;
        ki_desktop.options.labCpuMask = 0;
        ki_desktop.options.labCpuMaskSet = false;
    }
    localPalettesSelected = true;
    ki_desktop.paused = false;
    ki_desktop_reset();
    fprintf(
        stderr, "MAC_LOCAL_SELECTION mode=%s fighter=%u opponent=%u palettes=%u,%u cpu_mask=%u\n",
        picker == LocalPickerPractice ? "practice" : "lab", ki_desktop.pickerSession.characters[0],
        ki_desktop.pickerSession.characters[1], ki_desktop.pickerSession.palettes[0],
        ki_desktop.pickerSession.palettes[1], ki_desktop.game.combat.cpu_mask);
}

void ki_desktop_step_local_picker(void) {
    if (ki_desktop.backRequested) {
        ki_desktop_finish_local_picker(false);
        return;
    }
    /* P1 owns the next unlocked slot. Return and Start confirm that slot only. */
    unsigned side = ki_desktop.pickerSession.confirmed[0] ? 1 : 0;
    unsigned pickerHeld[2] = {0}, pickerEdges[2] = {0}, unused[2];
    pickerHeld[side] = ki_desktop.held[0];
    pickerEdges[side] = ki_desktop.edges[0];
    if (ki_desktop.startRequested) {
        ki_session_cabinet_input(&ki_desktop.pickerSession, 0, 1u << side);
    }
    /* Staying in this screen must not enter the regular session's attract loop. */
    ki_session_activity(&ki_desktop.pickerSession);
    ki_session_step(&ki_desktop.pickerSession, &ki_desktop.game, pickerHeld, pickerEdges, false,
                    false, unused);
    ki_desktop.startRequested = false;
    ki_desktop.edges[0] = ki_desktop.edges[1] = 0;

    ki_selection_backdrop_step(&pickerBackdrop);
    updatePickerArt();
    if (ki_desktop.audioEnabled) {
        if (ki_desktop.pickerSession.confirmed[side]) {
            unsigned fighter = ki_desktop.pickerSession.characters[side];
            KiSoundEvent name = {.tick = ki_desktop.pickerSession.ticks,
                                 .source = 0x880247f4,
                                 .value = ki_selection_name_cue(fighter, side),
                                 .character = fighter,
                                 .side = side,
                                 .direct = 1};
            ki_audio_event(NULL, &name);
        }
        ki_audio_tick();
    }
    if (ki_desktop.pickerSession.phase == KI_SESSION_CONFIRM) {
        ki_desktop_finish_local_picker(true);
    }
}

void ki_desktop_select_arcade(bool quitting) {
    if (ki_desktop.options.replay || ki_desktop.options.windowTest) {
        return;
    }
    unsigned credits = ki_desktop.session.cabinet ? ki_desktop.session.credits : 0;
    ki_desktop.practice.active = false;
    unsigned human = ki_desktop.options.selectedCharacters[0];
    ki_desktop.options.sessionEnabled = true;
    ki_desktop.options.labCpuMask = 0;
    ki_desktop.options.labCpuMaskSet = false;
    initDesktopSession(human, KI_CHARACTER_SABREWULF);
    ki_desktop.options.cabinet = ki_desktop.session.cabinet = true;
    ki_desktop_ensure_session_media();
    ki_desktop_ensure_cabinet_records();
    ki_desktop.session.records = &ki_desktop.cabinetRecords;
    ki_desktop_begin_arcade_run();
    ki_session_start_attract(&ki_desktop.session);
    if (quitting && credits) {
        ki_desktop.session.credits = credits;
        ki_desktop.session.phase = KI_SESSION_TITLE;
    }
    ki_desktop.options.selectedCharacters[0] = ki_desktop.session.characters[0];
    ki_desktop.options.selectedCharacters[1] = ki_desktop.session.characters[1];
    ki_selection_feedback(&ki_desktop.selection, ki_desktop.session.palettes,
                          ki_desktop.session.confirmed);
    ki_selection_step(&ki_desktop.selection, &ki_desktop.session);
    ki_desktop.paused = false;
    ki_desktop_clear_input();
    ki_desktop_reset();
    if (quitting) {
        ki_audio_flush();
    }
    ki_desktop_render();
}

bool ki_desktop_stage_available(int stage) {
    return stage == -1 ? ki_desktop_is_arcade() : stage >= 0 && (unsigned)stage < ki_stage_count();
}

void ki_desktop_jump_stage(int stage) {
    if (!ki_desktop_stage_available(stage)) {
        return;
    }
    ki_session_activity(&ki_desktop.session);
    ki_desktop.options.opponentStages = stage < 0;
    if (stage >= 0) {
        ki_desktop.manualStage = (unsigned)stage;
    }
    unsigned oldTick = ki_desktop.game.simulation.tick;
    KiSessionPhase oldPhase = ki_desktop.session.phase;
    ki_desktop_clear_input();
    ki_desktop.startRequested = ki_desktop.backRequested = false;
    ki_desktop.paused = false;
    ki_endurance_reset(&ki_desktop.endurance);
    if (ki_desktop_is_arcade()) {
        unsigned bout = ki_desktop.session.bout < KI_SESSION_LADDER_BOUTS
                            ? ki_desktop.session.bout
                            : KI_SESSION_LADDER_BOUTS - 1;
        if (!ki_session_debug_jump_ladder(&ki_desktop.session, bout)) {
            return;
        }
        ki_desktop_begin_arcade_run();
    } else {
        if (ki_desktop.options.sessionEnabled) {
            ki_desktop.session.phase = KI_SESSION_READY;
            ki_desktop.session.phase_ticks = 0;
            ki_desktop.session.clock_ticks = ki_desktop.session.fight_ticks = 0;
            ki_desktop.session.winner = 2;
            ki_desktop.session.reset_match = false;
            ki_desktop.session.records = NULL;
            for (unsigned p = 0; p < 2; ++p) {
                ki_desktop.options.selectedCharacters[p] = ki_desktop.session.characters[p];
            }
        }
        ki_desktop_select_stage(ki_desktop.manualStage);
        ki_desktop_reset_scene(true);
        if (ki_desktop.options.sessionEnabled) {
            for (unsigned p = 0; p < 2; ++p) {
                uint16_t colors[128], gradient[32];
                ki_selection_palette(&ki_desktop.selection, ki_desktop.session.characters[p],
                                     ki_desktop.session.palettes[p], colors, gradient);
                ki_fighters_palette(p, colors, gradient);
                ki_desktop.game.combat.commands[p].body_palette =
                    ki_selection_palette_id(&ki_desktop.selection, ki_desktop.session.characters[p],
                                            ki_desktop.session.palettes[p]);
            }
        }
    }
    fprintf(stderr,
            "STAGE_JUMP from_tick=%u from_phase=%s target=%s automatic=%u bout=%u "
            "restart=fight entry=manual_not_earned\n",
            oldTick, ki_session_phase_name(oldPhase),
            ki_desktop.options.opponentStages ? "automatic"
                                              : ki_stage_name_at(ki_desktop.manualStage),
            ki_desktop.options.opponentStages, ki_desktop.session.bout);
    ki_desktop_render();
}

static bool enhancedEndurance(void) {
    return ki_desktop.options.sessionEnabled && ki_desktop_enhanced_gameplay();
}

static void combatAudio(void *context, const KiSoundEvent *event) {
    /* The refill replaces this result before drawing its first frame. */
    if (event->direct && event->side == 1 && event->source == 0x88006fa4 &&
        practiceSkipsUltraVictory()) {
        return;
    }
    /* Practice keeps the normal stage music at low life, as on the N64. */
    if (ki_desktop.practice.active && event->direct && event->source == 0x880029f0) {
        return;
    }
    if (ki_practice_ultra_ready(&ki_desktop.practice) && event->direct && event->side == 1 &&
        event->source == 0x880031cc) {
        return;
    }
    if (ki_endurance_suppress_sound(&ki_desktop.endurance, &ki_desktop.session, &ki_desktop.game,
                                    enhancedEndurance(), event)) {
        return;
    }
    if (ki_desktop.endurance.active && enhancedEndurance() && event->direct &&
        event->source == 0x880029f0) {
        ki_audio_fight_music(ki_endurance_music_low(&ki_desktop.game), event->tick);
        return;
    }
    ki_audio_event(context, event);
}

static void tryEnduranceHandoff(void) {
    bool enduranceEntry = ki_endurance_step(&ki_desktop.endurance, &ki_desktop.session,
                                            &ki_desktop.game, ki_desktop_enhanced_gameplay());
    if (enduranceEntry) {
        unsigned cpu_side = ki_session_fight_side(&ki_desktop.session, 1);
        ki_desktop.game.combat.easy_combo_breakers =
            ki_desktop.easyComboBreakers || ki_desktop.session.breaker_ports == 3;
        ki_desktop.game.combat.bug_fixes = ki_desktop.bugFixes;
        ki_desktop.options.selectedCharacters[cpu_side] = ki_desktop.session.characters[1];
        uint16_t colors[128], gradient[32];
        ki_selection_palette(&ki_desktop.selection, ki_desktop.session.characters[1],
                             ki_desktop.session.palettes[1], colors, gradient);
        ki_fighters_palette(cpu_side, colors, gradient);
        ki_desktop.game.combat.commands[cpu_side].body_palette =
            ki_selection_palette_id(&ki_desktop.selection, ki_desktop.session.characters[1],
                                    ki_desktop.session.palettes[1]);
        if (ki_desktop_is_arcade()) {
            ki_desktop.game.combat.cpu_breaker_frequency = ki_desktop.arcadeBreakerFrequency;
            KiArcadeAiBout bout = {.human_character = ki_desktop.session.characters[0],
                                   .cpu_character = ki_desktop.session.characters[1],
                                   .stage = ki_desktop.game.simulation.stage,
                                   .difficulty = ki_desktop.game.cpu_ai_globals.difficulty};
            ki_desktop.paused = !ki_arcade_ai_endurance(&ki_desktop.arcadeCpu, &ki_desktop.game,
                                                        &bout, readHud74, NULL);
        }
        fprintf(stderr, "ENHANCED_ENDURANCE opponent=%u life=%u bar=%u level=%u\n",
                ki_desktop.session.characters[1],
                ki_desktop.game.combat.vitals[cpu_side ^ 1].life_q8,
                ki_desktop.game.combat.vitals[cpu_side ^ 1].second_bar,
                ki_desktop.game.cpu_ai_globals.difficulty.effective_level);
    }
    if (ki_desktop.endurance.active && ki_desktop.session.phase == KI_SESSION_FIGHT &&
        ki_desktop.audioEnabled && !ki_desktop.game.combat.finishing.result_owner &&
        !ki_desktop.game.combat.vitals[0].defeated && !ki_desktop.game.combat.vitals[1].defeated) {
        ki_audio_fight_music(ki_endurance_music_low(&ki_desktop.game), ki_desktop.session.ticks);
    }
}

/* A replay file supplies both players' held buttons for this tick. */
static void replayInput(void) {
    unsigned a, b;
    if (fscanf(ki_desktop.options.replay, "%u %u", &a, &b) != 2) {
        fprintf(stderr, "Replay ended before tick %u\n", sim.tick);
        exit(2);
    }
    ki_desktop.held[0] = a;
    ki_desktop.held[1] = b;
    for (unsigned p = 0; p < 2; ++p) {
        if (ki_desktop.options.sessionEnabled) {
            assert(ki_desktop.held[p] < 4096 &&
                   (ki_desktop.session.cabinet || !(ki_desktop.held[p] & 1024)));
            unsigned menu = ki_desktop.held[p] & ~replayMenuPrevious[p];
            if (menu & 1024) {
                ki_session_cabinet_input(&ki_desktop.session, 1u << p, 0);
            }
            if (menu & 2048) {
#ifndef KI_SDL_HOST
                ki_desktop_request_session_start(p);
#else
                ki_session_cabinet_input(&ki_desktop.session, 0, 1u << p);
#endif
            }
            replayMenuPrevious[p] = ki_desktop.held[p] & 3072;
            ki_desktop.edges[p] = ki_desktop.held[p] & ~ki_desktop.previous[p] & 1023;
            ki_desktop.held[p] &= 1023;
            ki_desktop.previous[p] = ki_desktop.held[p];
            continue;
        }
        assert(ki_desktop.held[p] < 1024);
        ki_desktop.edges[p] = ki_desktop.held[p] & ~ki_desktop.previous[p];
        ki_desktop.previous[p] = ki_desktop.held[p];
    }
}

/* The session as it was before this tick's step, to sound and log what changed. */
typedef struct {
    KiSessionPhase old;
    unsigned oldCredits, oldCoins, oldPhaseTicks;
    bool oldRecordsShortcut, waitingForContinue;
    unsigned priorConfirmed[2];
    int priorLadderScroll;
    bool joined, breakingTitle;
} SessionStep;

static SessionStep sessionStepBegin(void) {
    SessionStep step = {
        .old = ki_desktop.session.phase,
        .waitingForContinue = ki_desktop.session.continue_wait != 0,
        .oldCredits = ki_desktop.session.credits,
        .oldCoins = ki_desktop.session.cabinet_coin_serial,
        .oldPhaseTicks = ki_desktop.session.phase_ticks,
        .oldRecordsShortcut = ki_desktop.session.attract_records_shortcut,
        .priorConfirmed = {ki_desktop.session.confirmed[0], ki_desktop.session.confirmed[1]},
        .priorLadderScroll = ki_desktop.session.ladder_scroll};
#ifndef KI_SDL_HOST
    if (!ki_desktop.backRequested &&
        ki_session_can_join(&ki_desktop.session, ki_desktop.session.input_player,
                            ki_desktop.session.start_edges)) {
        ki_session_join(&ki_desktop.session, ki_desktop.session.input_player, ki_desktop.held);
        ki_desktop.session.start_edges = 0;
        ki_desktop.startRequested = false;
        ki_desktop.edges[0] = ki_desktop.edges[1] = 0;
        step.joined = true;
    }
#endif
    return step;
}

/* Steps the session clock with the owner's buttons first. */
static bool sessionAdvance(unsigned effective[2]) {
    unsigned owner =
        ki_desktop_is_arcade() && !ki_desktop.session.cabinet ? ki_desktop.session.input_player : 0;
    unsigned sessionHeld[2] = {ki_desktop.held[owner], ki_desktop.held[owner ^ 1]};
    unsigned sessionPressed[2] = {ki_desktop.edges[owner], ki_desktop.edges[owner ^ 1]};
    ki_desktop.session.portrait_starts = 0;
    if (ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE) {
        for (unsigned p = 0; p < 2; ++p) {
            unsigned port = owner ^ p;
            bool start = ki_desktop.options.replay ? (replayMenuPrevious[port] & 2048) != 0
                                                   : ki_desktop.controllerStart[port];
            if (start) {
                ki_desktop.session.portrait_starts |= 1u << p;
            }
        }
    }
#ifdef KI_CASTLE_CLOCK
    if (ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE && ki_desktop.session.portrait_long &&
        !ki_desktop.session.portrait_skip) {
        unsigned remaining;
        unsigned frame = ki_session_portrait_frame(&ki_desktop.session, &remaining);
        if (ki_session_portrait_poll(&ki_desktop.session, frame, remaining)) {
            fprintf(stderr, "CASTLE_POLL %u %u\n", frame, ki_desktop.session.phase_ticks);
        }
    }
#endif
    ki_desktop.session.cabinet_title_menu =
        ki_desktop.session.cabinet && ki_desktop.session.cabinet_freeplay;
    if (ki_desktop_title_active()) {
        sessionPressed[0] = sessionPressed[1] = 0;
    }
    if (ki_desktop.startRequested && ki_desktop.session.phase == KI_SESSION_SELECT) {
        ki_session_cabinet_input(&ki_desktop.session, 0, 1);
        ki_desktop.startRequested = false;
    }
#ifdef KI_CABINET_CLOCK
    if (cabinetClock.pending) {
        cabinetClock.pending = cabinetContinue(&cabinetClock, &ki_desktop.session, sessionHeld);
    }
    cabinetObserve(&ki_desktop.session, sessionHeld, sessionPressed);
#endif
    return ki_session_step_arcade_clock(&ki_desktop.session, &ki_desktop.game, sessionHeld,
                                        sessionPressed, ki_desktop.startRequested,
                                        ki_desktop.backRequested, effective);
}

static void sessionPhaseChanges(SessionStep *step) {
    KiSessionPhase old = step->old;
#ifdef KI_CASTLE_CLOCK
    if (old == KI_SESSION_LADDER && ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE &&
        castleClock.portrait_long && !ki_desktop.session.bout &&
        ki_desktop.session.characters[0] == KI_CHARACTER_COMBO &&
        ki_desktop.session.characters[1] == KI_CHARACTER_SABREWULF) {
        if (ki_desktop.session.portrait_long != castleClock.portrait_long) {
            fprintf(stderr, "Opening portrait cadence disagrees with decoder work\n");
            exit(2);
        }
    }
    if (old == KI_SESSION_VERSUS_MOVIE && ki_desktop.session.portrait_long) {
        fprintf(stderr, "CASTLE_OPTIONS %u %u %u %u\n", step->oldPhaseTicks,
                ki_desktop.session.breaker_ports, ki_desktop.session.speed_ports,
                ki_desktop.session.phase == KI_SESSION_MATCH_LOAD);
    }
#endif
    if (old != KI_SESSION_TITLE && ki_desktop.session.phase == KI_SESSION_TITLE) {
        titleRow = TITLE_ARCADE;
        titleScores = false;
        titleAfterCredits = old == KI_SESSION_CREDITS || old == KI_SESSION_INITIALS;
    }
    step->breakingTitle = ki_desktop.session.cabinet && old == KI_SESSION_TITLE &&
                          ki_desktop.session.phase == KI_SESSION_SELECT;
    if (step->breakingTitle) {
        if (ki_desktop.session.cabinet_freeplay) {
            drawTitleMenu(titleBreak.texture);
        } else {
            assert(ki_cabinet_title_draw(&ki_desktop.selection, titleBreak.texture,
                                         step->oldPhaseTicks + 1, ki_desktop.session.credits,
                                         ki_session_credit_price(&ki_desktop.session)));
        }
        ki_title_break_begin(&titleBreak);
    } else if (ki_desktop.session.phase != KI_SESSION_SELECT &&
               ki_desktop.session.phase != KI_SESSION_CONFIRM) {
        titleBreak.frame = KI_TITLE_BREAK_FRAMES;
    } else if (titleBreak.frame < KI_TITLE_BREAK_FRAMES) {
        ++titleBreak.frame;
    }
    if (old == KI_SESSION_VERSUS_CONTINUE && ki_desktop.session.phase == KI_SESSION_LADDER) {
        ki_desktop_begin_arcade_run();
    }
    if (old == KI_SESSION_FIGHT && ki_desktop.session.phase == KI_SESSION_RESULT &&
        ki_desktop.session.timed_out) {
        unsigned winner = ki_session_fight_side(&ki_desktop.session, ki_desktop.session.winner);
        if (!ki_combat_begin_timeout(&ki_desktop.game.combat, &ki_desktop.game.simulation, winner,
                                     ki_desktop.audioEnabled ? combatAudio : NULL, NULL)) {
            fprintf(stderr, "MAC_SESSION timeout result could not start\n");
        }
    }
    if (old == KI_SESSION_CONTINUE && step->waitingForContinue &&
        !ki_desktop.session.continue_wait && ki_desktop.session.phase == KI_SESSION_CONTINUE) {
        fprintf(stderr, "MAC_CONTINUE records_done=%u credits=%u\n", ki_desktop.session.ticks,
                ki_desktop.session.credits);
    }
    if (ki_desktop.session.cabinet && (step->oldCredits != ki_desktop.session.credits ||
                                       step->oldCoins != ki_desktop.session.cabinet_coin_serial ||
                                       old != ki_desktop.session.phase)) {
        fprintf(stderr,
                "MAC_CABINET tick=%u phase=%s credits=%u coins=%u input_player=%u continuing=%u\n",
                ki_desktop.session.ticks, ki_session_phase_name(ki_desktop.session.phase),
                ki_desktop.session.credits, ki_desktop.session.cabinet_coin_serial,
                ki_desktop.session.input_player + 1, ki_desktop.session.continuing);
    }
    if (ki_desktop_is_arcade() && old == KI_SESSION_SELECT &&
        ki_desktop.session.phase == KI_SESSION_CONFIRM && !ki_desktop.session.continuing) {
        ki_desktop_begin_arcade_run();
    }
    if (ki_desktop_is_arcade() && old == KI_SESSION_FIGHT &&
        ki_desktop.session.phase == KI_SESSION_RESULT) {
        finishArcadeFight();
    }
}

static void sessionRecordsAndSelection(const SessionStep *step) {
    KiSessionPhase old = step->old;
    if ((old != ki_desktop.session.phase &&
         ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE) ||
        (old != KI_SESSION_INITIALS && ki_desktop.session.phase == KI_SESSION_INITIALS) ||
        (ki_desktop.session.cabinet && old != KI_SESSION_CONTINUE && old != KI_SESSION_INITIALS &&
         ki_desktop.session.phase == KI_SESSION_CONTINUE)) {
        captureRecordsBackdrop(old, step->oldPhaseTicks);
    }
    ki_desktop.startRequested = ki_desktop.backRequested = false;
    if (ki_desktop.cabinetRecords.dirty) {
        recordSaveFailure =
            !ki_records_save(&ki_desktop.cabinetRecords, ki_desktop.options.recordsFile);
        ki_desktop.cabinetRecords.dirty = false;
        fprintf(stderr, "MAC_RECORDS save=%s path=%s\n", recordSaveFailure ? "failed" : "ok",
                KI_CPATH(ki_desktop.options.recordsFile));
    }
    if (ki_desktop.session.phase == KI_SESSION_SELECT ||
        ki_desktop.session.phase == KI_SESSION_CONFIRM ||
        ki_desktop.session.phase == KI_SESSION_LADDER) {
        ki_selection_backdrop_step(&selectionBackdrop);
        ki_selection_feedback(&ki_desktop.selection, ki_desktop.session.palettes,
                              ki_desktop.session.confirmed);
        if (ki_desktop.session.phase == KI_SESSION_LADDER) {
            ki_selection_ladder_step(&ki_desktop.selection, ki_desktop.session.characters);
        } else {
            ki_selection_step(&ki_desktop.selection, &ki_desktop.session);
        }
    }
}

static const char *stageSet(void) {
#ifdef KI_SDL_HOST
    return ki_sdl_choice("stages");
#else
    return [ki_desktop.presentationSettings.selections[@"stages"] UTF8String] ?: "ki1";
#endif
}

/* The Stages setting picks an automatic arcade bout's stage. KI1 keeps the
 * arcade's own arena. Random with Enhanced gameplay keeps the session's draw from the
 * opponent's Enhanced pool; KI2, or Random with Original gameplay, draws here from
 * that pool (KI2 stages only for KI2). A fixed-arena retry keeps its stage. */
static int automaticArena(void) {
    static uint32_t draw;
    static int last = -1;
    const KiSession *s = &ki_desktop.session;
    const int original = ki_stage_index_original(s->arena);
    const char *set = stageSet();
    if (!strcmp(set, "ki1")) {
        return original;
    }
    if (!strcmp(set, "random") && s->enhanced) {
        return s->arena_key && ki_stage_index(s->arena_key) >= 0 ? ki_stage_index(s->arena_key)
                                                                 : original;
    }
    if (s->fixed_arena && last >= 0) {
        return last;
    }
    const bool ki2Only = !strcmp(set, "ki2");
    const unsigned opponent = s->characters[1];
    const char *first = ki_session_enhanced_arena(opponent, 0);
    int pool[8];
    unsigned count = 0;
    for (uint32_t d = 0; first && d < 8; ++d) {
        const char *key = ki_session_enhanced_arena(opponent, d);
        if (d && key == first) {
            break; /* The pool repeats after its last entry. */
        }
        const int index = ki_stage_index(key);
        if (index >= 0 && (!ki2Only || !strncmp(key, "ki2-", 4))) {
            pool[count++] = index;
        }
    }
    if (!count) {
        return last = original;
    }
    draw = draw ?: (s->stage_rng ?: ki_desktop_random_seed()) | 1u; /* --stage-seed repeats it */
    draw ^= draw << 13;
    draw ^= draw >> 17;
    draw ^= draw << 5;
    return last = pool[draw % count];
}

/* Starts the match the session asked for. Returns false when it pauses. */
static bool resetSessionMatch(KiSessionPhase old) {
    bool advance = true;
#ifdef KI_CASTLE_CLOCK
    if (castleClock.active && castleClock.stage != KI1_STAGE_CASTLE_INTERIOR &&
        ki_desktop.session.phase == KI_SESSION_READY && !ki_desktop.session.bout) {
        ki_desktop.session.characters[1] = castleClock.cpu;
        ki_desktop.manualStage = ki_stage_index_original(castleClock.stage);
    }
#endif
    ki_endurance_reset(&ki_desktop.endurance);
    unsigned side = ki_session_fight_side(&ki_desktop.session, 0);
    for (unsigned p = 0; p < 2; ++p) {
        ki_desktop.options.selectedCharacters[p] = ki_desktop.session.characters[p ^ side];
    }
    int arena =
        ki_desktop.session.phase == KI_SESSION_ATTRACT_DEMO
            ? ki_stage_index_original(ki_desktop.session.cabinet ? ki_desktop.session.arena : 3)
        : (old == KI_SESSION_ATTRACT_MOVIE || old == KI_SESSION_ATTRACT_DEMO)
            ? (int)ki_desktop.manualStage
        : ki_desktop.session.mode == KI_SESSION_ARCADE && ki_desktop.options.opponentStages
            ? automaticArena()
            : (int)ki_desktop.manualStage;
    assert(arena >= 0);
    ki_desktop_select_stage((unsigned)arena);
    ki_desktop_reset();
    for (unsigned p = 0; p < 2; ++p) {
        ki_desktop.game.combat.vitals[p].score = ki_desktop.session.score[p ^ side];
        ki_desktop.game.hud.players[p].score = ki_desktop.session.score[p ^ side];
        uint16_t colors[128], gradient[32];
        ki_selection_palette(&ki_desktop.selection, ki_desktop.session.characters[p ^ side],
                             ki_desktop.session.palettes[p ^ side], colors, gradient);
        ki_fighters_palette(p, colors, gradient);
        ki_desktop.game.combat.commands[p].body_palette =
            ki_selection_palette_id(&ki_desktop.selection, ki_desktop.session.characters[p ^ side],
                                    ki_desktop.session.palettes[p ^ side]);
    }
    if (ki_desktop_is_arcade() && ki_desktop.session.phase == KI_SESSION_READY) {
        beginArcadeFight();
        if (ki_desktop.paused) {
            advance = false;
        }
    }
    if (ki_desktop_cabinet_demo()) {
        openCpuTrace();
        loadHud74();
        ki_desktop.paused = !ki_arcade_ai_attract_operator(
            &attractCpu, &ki_desktop.game, ki_desktop.session.characters[0],
            ki_desktop.session.characters[1], ki_desktop.session.arena,
            ki_desktop.arcadeDifficultySetting, arcadeDifficulty.adjustment, readHud74, NULL,
            ki_desktop.options.aiTrace);
        if (ki_desktop.paused) {
            advance = false;
        }
    }
    return advance;
}

static void sessionCabinetSounds(const SessionStep *step) {
    KiSessionPhase old = step->old;
    if (ki_desktop.session.cabinet) {
        ki_audio_cabinet_volume(
            ki_session_attract(&ki_desktop.session) ? ki_desktop.session.attract_volume : 255);
    }
    for (unsigned coin = step->oldCoins; coin < ki_desktop.session.cabinet_coin_serial; ++coin) {
        KiSoundEvent insert = {
            .tick = ki_desktop.session.ticks, .source = 0x88026bc0, .value = 3453, .direct = 1};
        ki_audio_event(NULL, &insert);
    }
    if (ki_desktop.session.cabinet && ki_desktop.session.phase == KI_SESSION_TITLE &&
        !titleAfterCredits) {
        /* Natural original records/coin route:0, welcome1360, then9.
         * Native update cadence remains the host clock policy. */
        unsigned tick = ki_desktop.session.phase_ticks;
        if (tick == 1 || tick == 2 || tick == 58) {
            KiSoundEvent title = {.tick = ki_desktop.session.ticks,
                                  .direct = 1,
                                  .source = tick == 1   ? 0x8802af74
                                            : tick == 2 ? 0x8802afa0
                                                        : 0x8802b0ac,
                                  .value = tick == 1   ? 0
                                           : tick == 2 ? 1360
                                                       : 9};
            ki_audio_event(NULL, &title);
        }
    }
    if (ki_desktop.session.cabinet && ki_desktop.session.mode == KI_SESSION_ARCADE &&
        ki_desktop.session.phase == KI_SESSION_SELECT && old != KI_SESSION_SELECT) {
        KiSoundEvent start = {
            .tick = ki_desktop.session.ticks, .source = 0x8802352c, .value = 1417, .direct = 1};
        ki_audio_event(NULL, &start);
    }
    if (step->joined) {
        /* 2352c: a challenger's Start plays the same sound as a fresh Start. */
        KiSoundEvent start = {
            .tick = ki_desktop.session.ticks, .source = 0x8802352c, .value = 1417, .direct = 1};
        ki_audio_event(NULL, &start);
    }
    if (step->breakingTitle) {
        KiSoundEvent shatter = {
            .tick = ki_desktop.session.ticks, .source = 0x88022c68, .value = 3135, .direct = 1};
        ki_audio_event(NULL, &shatter);
    }
}

static void sessionNameSounds(const SessionStep *step) {
    KiSessionPhase old = step->old;
    /* Each human lock owns its name, including a partial versus lock.
     * The forced CPU confirmation is not another human announcement. */
    if (old == KI_SESSION_SELECT) {
        for (unsigned p = 0; p < (ki_desktop.session.mode == KI_SESSION_ARCADE ? 1u : 2u); ++p) {
            if (!step->priorConfirmed[p] && ki_desktop.session.confirmed[p]) {
                unsigned side = ki_session_fight_side(&ki_desktop.session, p);
                KiSoundEvent name = {
                    .tick = ki_desktop.session.ticks,
                    .source = 0x880247f4,
                    .value = ki_selection_name_cue(ki_desktop.session.characters[p], side),
                    .character = ki_desktop.session.characters[p],
                    .side = side,
                    .direct = 1};
                ki_audio_event(NULL, &name);
            }
        }
    }
    /* 2a778 clears the scrolling guard;242b0 then announces the CPU
     * once via242f8. The existing scroll edge is the one-shot owner. */
    if (ki_desktop.session.mode == KI_SESSION_ARCADE &&
        ki_desktop.session.phase == KI_SESSION_LADDER && step->priorLadderScroll > 0 &&
        ki_desktop.session.ladder_scroll == 0) {
        unsigned side = ki_session_fight_side(&ki_desktop.session, 1);
        KiSoundEvent opponent = {.tick = ki_desktop.session.ticks,
                                 .source = 0x880242f8,
                                 .value =
                                     ki_selection_name_cue(ki_desktop.session.characters[1], side),
                                 .character = ki_desktop.session.characters[1],
                                 .side = side,
                                 .direct = 1};
        ki_audio_event(NULL, &opponent);
    }
}

static void sessionPhaseSounds(const SessionStep *step) {
    KiSessionPhase old = step->old;
    KiSoundEvent cue = {.tick = ki_desktop.session.ticks, .direct = 1};
    if (ki_session_portrait_logo_start(&ki_desktop.session)) {
        cue.source = 0x88025098;
        cue.value = 231;
        ki_audio_event(NULL, &cue);
    }
    if (ki_desktop.session.phase == old &&
        (old == KI_SESSION_VERSUS_CONTINUE ||
         (ki_desktop.session.cabinet && old == KI_SESSION_CONTINUE))) {
        /* The arcade sounds the next digit after drawing the current one. */
        int digit = ki_cabinet_continue_counter(ki_desktop.session.phase_ticks + 1);
        if (digit > 0 && digit < ki_cabinet_continue_counter(step->oldPhaseTicks + 1)) {
            KiSoundEvent count = {
                .tick = ki_desktop.session.ticks, .source = 0x88028794, .value = 1322, .direct = 1};
            ki_audio_event(NULL, &count);
        }
    }
    if (old == KI_SESSION_CONTINUE && ki_desktop.session.phase == KI_SESSION_GAME_OVER &&
        ki_desktop.session.cabinet) {
        ki_audio_event(NULL, &cue);
    }
    if (old != ki_desktop.session.phase || step->joined) {
        if (ki_desktop.session.phase == KI_SESSION_SELECT ||
            (ki_desktop.session.phase == KI_SESSION_LADDER && old != KI_SESSION_CONFIRM)) {
            cue.source = 0x88022e6c;
            cue.value = 9;
            /* The title can already be playing the selection loop. */
            if (step->breakingTitle && (titleAfterCredits || step->oldPhaseTicks >= 58)) {
                cue.source = 0;
            }
        } else if (ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE &&
                   !ki_desktop.session.portrait_long) {
            cue.source = 0x88025098;
            cue.value = 231;
        } else if (ki_desktop.session.phase == KI_SESSION_MATCH_LOAD) {
            cue.source = 0x8802b984;
            cue.value = 1416;
        } else if (ki_desktop.session.phase == KI_SESSION_VICTORY_MOVIE) {
            cue.source = 0x88023c68;
            unsigned display = ki_desktop.game.combat.finishing.display;
            cue.value = 5416 + 2 * (display >= 3 ? 2 : display);
        } else if ((ki_desktop.session.phase == KI_SESSION_INITIALS &&
                    !(ki_desktop.session.mode == KI_SESSION_ARCADE &&
                      ki_desktop.session.winner == 0 &&
                      ki_desktop.session.bout == KI_SESSION_LADDER_BOUTS)) ||
                   ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE ||
                   (ki_desktop.session.cabinet && ki_desktop.session.phase == KI_SESSION_CONTINUE &&
                    old != KI_SESSION_INITIALS)) {
            cue.source = 0x88027d10;
            /* 276B4..276D4 skips command14 on a final human win.
             * It is a channel3 loop, not a replacement for music0. */
            cue.value = 14;
        }
        if (cue.source) {
            ki_audio_event(NULL, &cue);
        }
    }
    if (ki_desktop.session.cabinet && ki_desktop.session.phase == KI_SESSION_CONTINUE &&
        !ki_desktop.session.continue_wait &&
        (old != KI_SESSION_CONTINUE || step->waitingForContinue)) {
        KiSoundEvent voice = {
            .tick = ki_desktop.session.ticks, .source = 0x88028614, .value = 1394, .direct = 1};
        ki_audio_event(NULL, &voice);
    }
}

static void sessionMovieSounds(const SessionStep *step) {
    KiSessionPhase old = step->old;
    if (ki_desktop.session.phase == KI_SESSION_ATTRACT_MOVIE) {
        if (old != ki_desktop.session.phase && !step->oldRecordsShortcut &&
            !(ki_desktop.session.cabinet && old == KI_SESSION_ATTRACT_DEMO)) {
            KiSoundEvent stop = {.tick = ki_desktop.session.ticks, .direct = 1};
            ki_audio_event(NULL, &stop);
        }
        if (ki_desktop.session.cabinet) {
            ki_attract_arcade_events(&attractMedia, ki_desktop.session.attract_cycle,
                                     ki_desktop.session.phase_ticks, ki_desktop.session.ticks,
                                     ki_audio_event, NULL);
        } else {
            ki_attract_media_events(&attractMedia, ki_desktop.session.attract_cycle,
                                    ki_desktop.session.phase_ticks, ki_desktop.session.ticks,
                                    ki_audio_event, NULL);
        }
    }
    if ((ki_desktop.session.phase == KI_SESSION_READY ||
         ki_desktop.session.phase == KI_SESSION_ATTRACT_DEMO) &&
        ki_desktop.session.phase_ticks == 32 && !ki_desktop_cabinet_demo() &&
        !ki_session_cpu_ready(&ki_desktop.session)) {
        KiSoundEvent cue = {.tick = ki_desktop.session.ticks, .direct = 1};
        cue.source = 0x8800c38c;
        cue.value = 1388;
        ki_audio_event(NULL, &cue);
    }
    if (ki_desktop.session.phase == KI_SESSION_VICTORY_MOVIE) {
        ki_movies_victory_events(&victoryMovies,
                                 ki_desktop.session.characters[ki_desktop.session.winner],
                                 ki_desktop.session.phase_ticks, ki_desktop.session.ticks,
                                 ki_desktop.session.winner, ki_audio_event, NULL);
    }
    if (ki_desktop.session.phase == KI_SESSION_ENDING_MOVIE) {
        ki_endings_events(&endings, ki_desktop.session.characters[0],
                          ki_desktop.session.phase_ticks, ki_desktop.session.ticks, ki_audio_event,
                          NULL);
    }
    if (ki_desktop.session.phase != old &&
        (old == KI_SESSION_ENDING_MOVIE || old == KI_SESSION_CREDITS ||
         ki_desktop.session.phase == KI_SESSION_CREDITS)) {
        KiSoundEvent stop = {.tick = ki_desktop.session.ticks, .source = 0x8802bdd8, .direct = 1};
        ki_audio_event(NULL, &stop);
    }
    if (ki_desktop.session.phase == KI_SESSION_TITLE && old != KI_SESSION_TITLE &&
        titleAfterCredits) {
        KiSoundEvent title = {
            .tick = ki_desktop.session.ticks, .source = 0x88022e6c, .value = 9, .direct = 1};
        ki_audio_event(NULL, &title);
    }
    if (ki_desktop.session.phase == KI_SESSION_BOSS_MOVIE) {
        ki_boss_events(&endings, ki_desktop.session.boss_movie_kind, ki_desktop.session.phase_ticks,
                       ki_desktop.session.ticks, ki_audio_event, NULL);
    }
    if (ki_desktop.session.phase == KI_SESSION_CREDITS) {
        ki_credits_events(ki_desktop.session.phase_ticks, ki_desktop.session.ticks, ki_audio_event,
                          NULL);
    }
}

static bool stepSession(unsigned effective[2], bool *cpuFightTick) {
    ki_session_set_enhanced(&ki_desktop.session, ki_desktop_enhanced_gameplay());
    tryEnduranceHandoff();
    SessionStep step = sessionStepBegin();
    bool advance = sessionAdvance(effective);
    sessionPhaseChanges(&step);
    KiSessionPhase old = step.old;
    sessionRecordsAndSelection(&step);
    if (ki_desktop.session.reset_match && !resetSessionMatch(old)) {
        advance = false;
    }
    *cpuFightTick = ki_session_cpu_active(&ki_desktop.session, ki_desktop.game.simulation.tick);
    if (ki_desktop.audioEnabled) {
        syncAudioContexts();
        sessionCabinetSounds(&step);
        sessionNameSounds(&step);
        sessionPhaseSounds(&step);
        sessionMovieSounds(&step);
    }
    if (old != ki_desktop.session.phase || step.joined) {
        fprintf(stderr, "MAC_SESSION tick=%u phase=%s mode=%u bout=%u winner=%u fighters=%u,%u\n",
                ki_desktop.session.ticks, ki_session_phase_name(ki_desktop.session.phase),
                ki_desktop.session.mode, ki_desktop.session.bout, ki_desktop.session.winner,
                ki_desktop.session.characters[0], ki_desktop.session.characters[1]);
    }
    return advance;
}

/* Drop taps on the CPU-controlled side in Arcade. */
static void sessionEdges(const unsigned effective[2], bool eyedolReadyInput) {
    for (unsigned p = 0; p < 2; ++p) {
        unsigned taps = (ki_desktop_is_arcade() && (ki_desktop.game.combat.cpu_mask & (1u << p)))
                            ? 0
                            : ki_desktop.edges[p];
        ki_desktop.edges[p] = ki_desktop.session.phase == KI_SESSION_ATTRACT_DEMO
                                  ? (effective[p] & ~ki_desktop.game.previous_held[p])
                              : ki_desktop.session.phase == KI_SESSION_FIGHT || eyedolReadyInput
                                  ? (taps | (effective[p] & ~ki_desktop.game.previous_held[p]))
                                  : 0;
    }
}

static void coreInput(const unsigned effective[2], KiInput in[2]) {
    for (unsigned p = 0; p < 2; ++p) {
        in[p] = (KiInput){.direction = !!(effective[p] & 2) - !!(effective[p] & 1),
                          .up = !!(effective[p] & 4),
                          .down = !!(effective[p] & 8),
                          .attacks = (effective[p] >> 4) & 63,
                          .pressed_attacks = (ki_desktop.edges[p] >> 4) & 63,
                          .pressed_up = !!(ki_desktop.edges[p] & 4)};
    }
    if (ki_desktop.options.demo) {
        demo_input(sim.tick, 2, in);
    }
}

/* Steps the core from recorded input, a CPU driver or the practice lab.
 * Returns false when the CPU driver stops. */
static bool stepRecordedCore(const unsigned effective[2], bool cpuFightTick) {
    bool stopped = false;
    KiTickInput record = {.tick = sim.tick,
                          .held = {effective[0], effective[1]},
                          .pressed = {ki_desktop.edges[0], ki_desktop.edges[1]}};
    if (ki_desktop.options.sessionEnabled) {
        if (ki_desktop.session.phase != KI_SESSION_FIGHT &&
            ki_desktop.session.phase != KI_SESSION_ATTRACT_DEMO) {
            record.pressed[0] = record.pressed[1] = 0;
        } else if (ki_desktop.session.phase == KI_SESSION_FIGHT &&
                   ki_desktop.session.mode == KI_SESSION_ARCADE) {
            record.pressed[ki_session_fight_side(&ki_desktop.session, 1)] = 0;
        }
    }
    if (!ki_practice_prepare_tick(&ki_desktop.practice, &ki_desktop.game, &record,
                                  ki_desktop.audioEnabled ? ki_audio_event : NULL, NULL)) {
        fprintf(stderr, "MAC_PRACTICE timeout result could not start\n");
    }
    unsigned diagnosticHeld[2] = {record.held[0], record.held[1]},
             diagnosticPressed[2] = {record.pressed[0], record.pressed[1]};
    ki_diagnostics_event("core-input", &ki_desktop.game, &ki_desktop.session, diagnosticHeld,
                         diagnosticPressed, ki_desktop.startRequested, ki_desktop.backRequested,
                         ki_desktop_current_cpu());
    int choices[2] = {-1, -1};
    if (ki_desktop.options.idleChoices &&
        fscanf(ki_desktop.options.idleChoices, "%d %d", &choices[0], &choices[1]) != 2) {
        fprintf(stderr, "Idle choices ended before tick %u\n", sim.tick);
        exit(2);
    }
    if (ki_desktop_cpu_driven() || ki_desktop_cabinet_demo()) {
        KiArcadeAi *driver = ki_desktop_current_cpu();
        unsigned cpu = ki_desktop.game.combat.cpu_mask != 1;
        record.held[cpu] = record.pressed[cpu] = 0;
        if (!cpuFightTick && ki_desktop.session.phase != KI_SESSION_READY) {
            record.held[cpu ^ 1] = record.pressed[cpu ^ 1] = 0;
        }
        bool stepped;
#ifdef KI_CABINET_CLOCK
        if (cabinetClock.active && (driver != &ki_desktop.arcadeCpu ||
            !cabinetStep(driver, &ki_desktop.game, &record,
                         ki_desktop.audioEnabled ? combatAudio : NULL))) {
            cabinetClock.active = false;
            fprintf(driver->trace, "ARCADE_AI CLOCK source=PROVISIONAL tick=%u\n", record.tick);
        }
        if (cabinetClock.active) {
            stepped = true;
        } else
#endif
#ifdef KI_CASTLE_CLOCK
        if (castleClock.active) {
            stepped = castleStep(driver, &ki_desktop.game, &record, cpuFightTick, readHud74,
                                 castleSound, driver);
            if (!stepped) {
                fprintf(stderr, "CASTLE_CLOCK unsupported tick=%u\n", record.tick);
                exit(2);
            }
            const KiActorCommands *commands = ki_desktop.game.combat.commands;
            fprintf(driver->trace, "GLOW %u %u %u\n", record.tick, commands[0].glow_override,
                    commands[1].glow_override);
        } else
#endif
        {
            stepped =
                cpuFightTick
                    ? ki_arcade_ai_step(driver, &ki_desktop.game, ki_hit_effects_bank(), &record,
                                        ki_desktop.audioEnabled ? combatAudio : NULL, NULL)
                    : ki_arcade_ai_step_inactive(
                          driver, &ki_desktop.game, ki_hit_effects_bank(), &record,
                          ki_desktop.audioEnabled ? combatAudio : NULL, NULL);
        }
        if (!stepped) {
            ki_desktop.paused = true;
            stopped = true;
            fprintf(stderr, "ARCADE_AI_STOP source=%08x read=%08x; Return restarts the fight\n",
                    driver->source_pc, driver->read_address);
        }
    } else if (!ki_game_step_sound(&ki_desktop.game, ki_hit_effects_bank(), &record, choices,
                                   ki_desktop.options.particleReference ? referenceParticleRandom
                                                                        : NULL,
                                   NULL, ki_desktop.audioEnabled ? combatAudio : NULL, NULL)) {
        fprintf(stderr, "Invalid tick/input/idle choice\n");
        exit(2);
    }
    return !stopped;
}

/* Original c33c: first-bar recovery uses the existing core countdown,
 * with a distinct READY cue at80. Observe an advancing edge so a frozen
 * frame cannot replay it; presentation must not reset either fighter. */
static void readyCue(unsigned previousRoundTicks) {
    bool observe = false;
#ifdef KI_CABINET_CLOCK
    observe = cabinetClock.active && !ki_desktop.audioEnabled;
#endif
    if ((ki_desktop.audioEnabled || observe) && !ki_desktop_cabinet_demo() &&
        !(ki_desktop.options.sessionEnabled && ki_session_cpu_ready(&ki_desktop.session)) &&
        previousRoundTicks > 80 && ki_desktop.game.combat.round_ticks == 80) {
        KiSoundEvent cue = {.tick = ki_desktop.options.sessionEnabled ? ki_desktop.session.ticks
                                                                      : sim.tick,
                            .source = 0x8800c38c,
                            .value = ki_stage_original() == KI1_STAGE_SKY_PLATFORM ? 1360 : 1386,
                            .direct = 1};
#ifdef KI_CABINET_CLOCK
        if (observe) {
            /* The refill command is issued outside the actor step. Use
             * fight-relative ticks like the other muted clock requests. */
            cue.tick = sim.tick;
            castleSound(&ki_desktop.arcadeCpu, &cue);
            return;
        }
#endif
        ki_audio_event(NULL, &cue);
    }
}

static void traceTick(uint64_t start, const KiInput in[2], const unsigned effective[2]) {
    unsigned cost = ki_ticks() - start;
    if (ki_desktop.options.traces.state) {
        fprintf(ki_desktop.options.traces.state, "%u,%08x\n", sim.tick,
                ki_game_hash(&ki_desktop.game));
    }
    if (ki_desktop.options.traces.core_state) {
        fprintf(ki_desktop.options.traces.core_state, "%u,%08x\n", sim.tick,
                ki_game_hash_without_chicago_rooftop_feedback(&ki_desktop.game));
    }
    ++ki_desktop.totalTicks;
    tickCost += cost;
    if (cost > maxTickCost) {
        maxTickCost = cost;
    }
    ki_app_trace_frame(&ki_desktop.options.traces, &ki_desktop.game,
                       ki_desktop.options.sessionEnabled ? &ki_desktop.session : NULL, in,
                       effective, ki_desktop.edges);
}

static void applyPracticeRefresh(KiPracticeRefresh practiceRefresh, bool refillInPlace,
                                 bool ultraRefill) {
    switch (practiceRefresh) {
    case KI_PRACTICE_REFRESH_HEALTH:
        ki_practice_apply_health(&ki_desktop.practice, &ki_desktop.game);
        break;
    case KI_PRACTICE_REFRESH_ROUND:
        if (!refillInPlace) {
            const KiAnnouncerState comboResult = ki_desktop.game.combat.announcer;
            const bool keepComboResult = ki_desktop.game.combat.result_mode == KI_RESULT_ORDINARY;
            ki_desktop_clear_menu_input();
            reset_scene(true, true, false);
            if (keepComboResult) {
                ki_practice_keep_combo_result(&ki_desktop.practice, &comboResult,
                                              ki_desktop.game.hud.tick);
            }
        }
        /* The preset restores Player 2 at the low-life threshold. Mark the
         * notice as handled so the refill won't replay the slide cue. */
        if (ultraRefill) {
            ki_desktop.game.combat.announcer.music_flags |= 1u << 1;
        }
        break;
    case KI_PRACTICE_KEEP_HEALTH:
        break;
    }
}

void ki_desktop_tick(void) {
    if (comboReplay.challenge) {
        if (comboReplay.complete) {
            ki_desktop_combo_restart(true);
        } else {
            comboTick(false);
        }
        return;
    }
    if (checkpointHold) {
        if (!(ki_desktop.edges[0] | ki_desktop.edges[1])) {
            return;
        }
        checkpointHold = false;
    }
    ki_diagnostics_maintain();
    diagnosticEvent("tick-begin");
    if ((ki_desktop_cpu_driven() || ki_desktop_cabinet_demo()) &&
        ki_desktop_current_cpu()->stopped) {
        return;
    }
    if (ki_desktop.options.replay) {
        replayInput();
    }
    diagnosticEvent("input-sampled");
    unsigned effective[2] = {ki_desktop.held[0], ki_desktop.held[1]};
    bool advance = true;
    bool cpuFightTick = !ki_desktop_is_arcade();
    if (ki_desktop.options.sessionEnabled) {
        bool eyedolReadyInput = ki_desktop.session.phase == KI_SESSION_READY &&
                                ki_session_eyedol_cpu_active(&ki_desktop.session);
        advance = stepSession(effective, &cpuFightTick);
        sessionEdges(effective, eyedolReadyInput);
    }
    KiInput in[2];
    coreInput(effective, in);
    unsigned previousRoundTicks = ki_desktop.game.combat.round_ticks;
    const unsigned priorComboTimer = ki_desktop.game.combat.announcer.timer[0];
    uint64_t start = ki_ticks();
    if (advance) {
        if (ki_desktop.options.demo) {
            ki_game_tick_sound(&ki_desktop.game, ki_hit_effects_bank(), in,
                               ki_desktop.audioEnabled ? combatAudio : NULL, NULL);
        } else if (!stepRecordedCore(effective, cpuFightTick)) {
            advance = false;
        }
    }
    if (ki_desktop.options.sessionEnabled) {
        ki_game_arcade_clock_update_hud(&ki_desktop.game);
    }
    if (advance && ki_desktop.options.sessionEnabled) {
        tryEnduranceHandoff();
    }
    if (advance && ki_desktop.practice.active) {
        KiComboKind kind;
        const unsigned hits = ki_combo_practice_result(&ki_desktop.game, 0, priorComboTimer, &kind);
        if (hits) {
            comboRecordPractice(sim.fighters[0].character, kind, hits);
        }
    }
    diagnosticEvent("core-complete");
    /* Let the final knockdown complete, then refill before drawing the result. */
    const bool skipPose = advance && practiceSkipsUltraVictory() &&
                          (ki_desktop.game.combat.finishing.result_owner & 1) &&
                          ki_desktop.game.combat.vitals[1].defeated;
    const bool missedFinisher =
        advance && ki_practice_missed_finisher(&ki_desktop.practice, &ki_desktop.game);
    const KiPracticeRefresh practiceRefresh =
        skipPose || missedFinisher
            ? KI_PRACTICE_REFRESH_ROUND
            : ki_practice_health_refresh(&ki_desktop.practice, &ki_desktop.game);
    const bool ultraRefill = ki_practice_ultra_ready(&ki_desktop.practice) &&
                             practiceRefresh == KI_PRACTICE_REFRESH_ROUND &&
                             ki_desktop.game.combat.result_mode == KI_RESULT_ORDINARY;
    const bool refillInPlace = skipPose || (advance && ultraRefill && !sim.stage_fall_ticks &&
                                            !sim.stage_fall_scene.disabled);
    if (refillInPlace) {
        refillPracticeInPlace(skipPose);
    }
    if (advance) {
        advanceStageVisual();
        ki_diagnostics_checkpoint(&ki_desktop.game, &ki_desktop.session);
        readyCue(previousRoundTicks);
    }
    if (ki_desktop.options.sessionEnabled) {
        ki_app_trace_session(ki_desktop.options.traces.session, &ki_desktop.session,
                             &ki_desktop.game, effective, ki_desktop.options.opponentStages);
    }
    if (ki_desktop.audioEnabled) {
        ki_audio_tick();
    }
    ki_app_trace_announcer(ki_desktop.options.traces.announcer, &ki_desktop.game);
    traceTick(start, in, effective);
    diagnosticEvent("tick-complete");
    ki_desktop.edges[0] = ki_desktop.edges[1] = 0;
    applyPracticeRefresh(practiceRefresh, refillInPlace, ultraRefill);
}

/* Source23008 caches the prior image dimmed once. Compose the exact outgoing
 * owner even when the host publishes only every N ticks; no gameplay advances. */
static void captureRecordsBackdrop(KiSessionPhase phase, unsigned ticks) {
    if (phase == KI_SESSION_CREDITS) {
        /* 2BE04 calls2C9B8 after credits: final records start on black. */
        memset(recordsBackdrop, 0, sizeof recordsBackdrop);
        return;
    }
    KiSessionPhase current = ki_desktop.session.phase;
    unsigned currentTicks = ki_desktop.session.phase_ticks;
    ki_desktop.session.phase = phase;
    ki_desktop.session.phase_ticks = ticks;
    ki_desktop_render();
    const uint16_t *source = pixels[frameIndex ^ 1];
    bool movie = phase == KI_SESSION_VICTORY_MOVIE;
    for (unsigned i = 0; i < 320 * 240; ++i) {
        unsigned c = source[i];
        unsigned bgr = movie ? c : (((c >> 11) & 31) | ((c >> 1) & 992) | ((c & 62) << 9));
        recordsBackdrop[i] = (uint16_t)((bgr & 0x7bde) >> 1);
    }
    ki_desktop.session.phase = current;
    ki_desktop.session.phase_ticks = currentTicks;
}

static void line(uint16_t *p, int x, int y, int x1, int y1, uint16_t color) {
    int dx = abs(x1 - x), sx = x < x1 ? 1 : -1, dy = -abs(y1 - y), sy = y < y1 ? 1 : -1,
        error = dx + dy;
    for (;;) {
        if ((unsigned)x < 320 && (unsigned)y < 240) {
            p[y * 320 + x] = color;
        }
        if (x == x1 && y == y1) {
            break;
        }
        int twice = 2 * error;
        if (twice >= dy) {
            error += dy;
            x += sx;
        }
        if (twice <= dx) {
            error += dx;
            y += sy;
        }
    }
}

static int omit_fighter_ground(void *context, uint16_t *p, const KiFighter *f, const uint8_t *raw,
                               size_t bytes, const uint16_t *palette) {
    (void)context;
    (void)p;
    (void)f;
    (void)raw;
    (void)bytes;
    (void)palette;
    return 1;
}

static int draw_fighter_ground(uint16_t *p, const KiGame *g, unsigned flags, void *context) {
    (void)context;
    KiStageFighterGroundContext ground_context = {g, flags & KI_STAGE_ACTORS_BGR};
    KiSurface surface = {.buffer = p,
                         .bgr = flags & KI_STAGE_ACTORS_BGR,
                         .fighter_ground = ki_stage_fighter_ground,
                         .fighter_ground_context = &ground_context,
                         .fighter_ground_reverse = 1};
    ki_fighters_present(g);
    ki_fighters_draw_begin(&surface, &g->simulation);
    ki_fighters_draw_end(&surface);
    return 1;
}

static int draw_actors(uint16_t *p, const KiGame *g, unsigned bgr, void *context) {
    (void)context;
    KiStageFighterGroundContext ground_context = {g, bgr & KI_STAGE_ACTORS_BGR};
    bool imported_ground = ki_stage_is_ki2();
    KiSurface surface = {.buffer = p,
                         .bgr = bgr & KI_STAGE_ACTORS_BGR,
                         .fighter_ground = (bgr & KI_STAGE_ACTORS_NO_GROUND) ? omit_fighter_ground
                                           : imported_ground ? ki_stage_fighter_ground
                                                             : NULL,
                         .fighter_ground_context = &ground_context,
                         .fighter_ground_reverse = imported_ground,
                         .project_point = ki_stage_is_ki2_projected() ? ki_stage_project_point
                                          : ki_stage_is_ki2_bridge() ? ki_stage_bridge_project_point
                                                                     : NULL,
                         .project_context = (void *)g};
    if (bgr & KI_STAGE_ACTORS_TINT_ONLY) {
        ki_fighters_tint(&surface, &g->combat.finishing, g->combat.announcer.danger_dialog);
        return 1;
    }
    const bool fall_victim = (bgr & KI_PROJECTED_ACTORS_FALL_VICTIM) != 0;
    if (fall_victim || g->simulation.stage_fall_scene.disabled) {
        if (fall_victim || g->simulation.stage_fall_scene.draw_body) {
            KiSimulation view = g->simulation;
            view.fighters[0].shadow_hidden = view.fighters[1].shadow_hidden = true;
            ki_fighters_present(g);
            ki_fighters_draw_begin(&surface, &view);
            ki_fighters_draw_player(&surface, &view, view.stage_fall_player);
            ki_fighters_draw_end(&surface);
        }
        return 1;
    }
    if (!(bgr & KI_STAGE_ACTORS_NO_TINT)) {
        ki_fighters_tint(&surface, &g->combat.finishing, g->combat.announcer.danger_dialog);
    }
    ki_fighters_present(g);
    if (ki_desktop.endurance.active && ki_desktop.options.sessionEnabled &&
        (ki_desktop.session.phase == KI_SESSION_FIGHT ||
         ki_desktop.session.phase == KI_SESSION_RESULT)) {
        KiEffect corpse = ki_endurance_corpse(&ki_desktop.endurance, g);
        /* Establish the surface pixel format before the standalone body draw. */
        ki_fighters_draw_begin(&surface, &g->simulation);
        ki_fighters_draw_projectile(&surface, &corpse);
        ki_fighters_draw_end(&surface);
    }
    ki_hit_effects_draw_state(&surface, &g->simulation, &g->effects);
    ki_stage_front(p, g);
    ki_fighters_finish(&surface, &g->combat.finishing);
    return 1;
}

static void advanceStageVisual(void) {
    diagnosticEvent("stage-visual");
    ki_stage_sound_sink(ki_desktop.audioEnabled ? ki_audio_event : NULL, NULL);
    ki_stage_tick(&ki_desktop.game);
    ki_stage_bind_physics(&ki_desktop.game);
    if (ki_stage_is_ki2_projected()) {
        assert(ki_stage_compose(feedbackScene, &ki_desktop.game, draw_actors, NULL));
    }
    if (sim.stage != KI1_STAGE_CHICAGO_ROOFTOP || sim.stage_fall_scene.disabled) {
        return;
    }
    assert(ki_stage_compose(feedbackScene, &ki_desktop.game, draw_actors, NULL));
    uint16_t bgr[320 * 240];
    for (unsigned i = 0; i < 320 * 240; ++i) {
        unsigned c = feedbackScene[i];
        bgr[i] = (uint16_t)(((c >> 11) & 31) | ((c >> 1) & 992) | ((c & 62) << 9));
    }
    ki_projected_scene7_feedback(&ki_desktop.game.projected_scene7, sim.tick, bgr);
}

/* Additional actor tiles use shifted copies of projected positions only.
 * No world coordinates, arena bounds, game state or gameplay camera change. */
static void wideActorTile(int shift) {
    KiSimulation view = ki_desktop.game.simulation;
    KiEffectsState effects = ki_desktop.game.effects;
    for (unsigned p = 0; p < 2; ++p) {
        view.fighters[p].screen_x += shift;
        view.fighters[p].screen_x_q16 += shift * 65536;
    }
    for (unsigned i = 0; i < 32; ++i) {
        effects.actors[i].sx += shift * 65536;
    }
    KiSurface surface = {.buffer = wideTile, .projection_offset_x = shift};
    ki_fighters_tint(&surface, &ki_desktop.game.combat.finishing,
                     ki_desktop.game.combat.announcer.danger_dialog);
    ki_fighters_present(&ki_desktop.game);
    ki_hit_effects_draw_state(&surface, &view, &effects);
    ki_fighters_finish(&surface, &ki_desktop.game.combat.finishing);
}

static void composeWide(const uint16_t *center) {
    assert(ki_stage_wide_background(widePixels, ki_stage_scroll(sim.camera_x_q8),
                                    (sim.camera_y_q8 - 218112) / 256));
    for (unsigned side = 0; side < 2; ++side) {
        memset(wideTile, 0, sizeof wideTile);
        for (unsigned y = 0; y < 240; ++y) {
            for (unsigned x = 0; x < KI_WIDE_MARGIN; ++x) {
                wideTile[y * 320 + (side ? 160 + x : 160 - KI_WIDE_MARGIN + x)] =
                    widePixels[y * KI_WIDE_WIDTH + (side ? KI_WIDE_MARGIN + 320 + x : x)];
            }
        }
        wideActorTile(side ? -160 : 160);
        for (unsigned y = 0; y < 240; ++y) {
            for (unsigned x = 0; x < KI_WIDE_MARGIN; ++x) {
                widePixels[y * KI_WIDE_WIDTH + (side ? KI_WIDE_MARGIN + 320 + x : x)] =
                    wideTile[y * 320 + (side ? 160 + x : 160 - KI_WIDE_MARGIN + x)];
            }
        }
    }
    for (unsigned y = 0; y < 240; ++y) {
        memcpy(widePixels + y * KI_WIDE_WIDTH + KI_WIDE_MARGIN, center + y * 320, 640);
    }
    /* 428x240 at3x, cropped by2 output pixels each side = exact1280x720.
     * Center320x240 is an exact3x image, with no fractional sprite scaling. */
    ki_desktop.imageWidth = 1280;
    ki_desktop.imageHeight = 720;
    for (unsigned y = 0; y < 720; ++y) {
        for (unsigned x = 0; x < 1280; ++x) {
            unsigned c = widePixels[(y / 3) * KI_WIDE_WIDTH + (x + 2) / 3], r = c >> 11,
                     g = (c >> 6) & 31, b = (c >> 1) & 31, i = (y * 1280 + x) * 4;
            ki_desktop.rgba[i] = (r << 3) | (r >> 2);
            ki_desktop.rgba[i + 1] = (g << 3) | (g >> 2);
            ki_desktop.rgba[i + 2] = (b << 3) | (b >> 2);
            ki_desktop.rgba[i + 3] = 255;
        }
    }
}

/* Menus, movies and records draw in the selection format; fights do not. */
static bool sessionScreenShown(void) {
    bool select = ki_desktop.options.sessionEnabled &&
                  (ki_desktop.session.phase == KI_SESSION_SELECT ||
                   ki_desktop.session.phase == KI_SESSION_CONFIRM ||
                   ki_desktop.session.phase == KI_SESSION_TITLE ||
                   ki_desktop.session.phase == KI_SESSION_LADDER ||
                   ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE ||
                   ki_desktop.session.phase == KI_SESSION_MATCH_LOAD ||
                   ki_desktop.session.phase == KI_SESSION_VICTORY_MOVIE ||
                   ki_desktop.session.phase == KI_SESSION_ENDING_MOVIE ||
                   ki_desktop.session.phase == KI_SESSION_CREDITS ||
                   ki_desktop.session.phase == KI_SESSION_BOSS_MOVIE ||
                   ki_desktop.session.phase == KI_SESSION_ATTRACT_MOVIE ||
                   ki_desktop.session.phase == KI_SESSION_INITIALS ||
                   ki_desktop.session.phase == KI_SESSION_ATTRACT_RECORDS ||
                   ki_desktop.session.phase == KI_SESSION_COMPLETE);
    bool cabinetResult =
        ki_desktop.session.cabinet && (ki_desktop.session.phase == KI_SESSION_CONTINUE ||
                                       ki_desktop.session.phase == KI_SESSION_GAME_OVER);
    select |= cabinetResult || ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE;
    select |= ki_desktop.localPicker != LocalPickerClosed;
    return select;
}

static bool cabinetResultShown(void) {
    return ki_desktop.session.cabinet && (ki_desktop.session.phase == KI_SESSION_CONTINUE ||
                                          ki_desktop.session.phase == KI_SESSION_GAME_OVER);
}

static void drawCabinetResult(uint16_t *p) {
    memcpy(p, recordsBackdrop, sizeof recordsBackdrop);
    if (ki_desktop.session.continue_wait) {
        return;
    }
    if (ki_desktop.session.phase == KI_SESSION_CONTINUE) {
        if (ki_desktop.session.cabinet_freeplay) {
            ki_cabinet_home_continue_draw(&ki_desktop.selection, p, ki_desktop.session.phase_ticks);
        } else {
            ki_cabinet_continue_draw(&ki_desktop.selection, p,
                                     ki_cabinet_continue_counter(ki_desktop.session.phase_ticks),
                                     ki_desktop.session.credits,
                                     ki_session_credit_price(&ki_desktop.session), 0,
                                     (int)ki_desktop.session.phase_ticks - 1);
        }
    } else {
        ki_cabinet_game_over_draw(&ki_desktop.selection, p);
    }
}

static void drawCabinetTitle(uint16_t *p) {
    if (ki_desktop_title_active()) {
        drawTitleMenu(p);
    } else if (ki_desktop.session.cabinet_freeplay) {
        assert(ki_cabinet_home_title_draw(p));
    } else {
        assert(ki_cabinet_title_draw(&ki_desktop.selection, p, ki_desktop.session.phase_ticks + 1,
                                     ki_desktop.session.credits,
                                     ki_session_credit_price(&ki_desktop.session)));
    }
}

static void drawInitials(uint16_t *p) {
    memcpy(p, recordsBackdrop, sizeof recordsBackdrop);
    KiRecordEntryVisual visual = {.qualify_only =
                                      ki_session_has_ladder_initials(&ki_desktop.session),
                                  .grid_x = ki_desktop.session.initial_draw_x,
                                  .grid_y = ki_desktop.session.initial_draw_y,
                                  .cursor = ki_desktop.session.initial_draw_cursor,
                                  .blink = ki_desktop.session.initial_blink,
                                  .completion_ticks = ki_desktop.session.initial_draw_completion,
                                  .remaining_ticks = ki_desktop.session.initial_remaining,
                                  .origin_x = 80,
                                  .winner = ki_desktop.session.winner == 0};
    ki_records_initials_draw(&ki_desktop.selection, p, &ki_desktop.session.pending_record,
                             ki_desktop.session.record_flags, &visual);
}

static void drawAttractRecords(uint16_t *p) {
    if (ki_desktop.session.cabinet) {
        ki_records_attract_draw(&ki_desktop.selection, p, &ki_desktop.cabinetRecords,
                                ki_desktop.session.phase_ticks);
    } else {
        ki_records_short_attract_draw(&ki_desktop.selection, p, &ki_desktop.cabinetRecords,
                                      ki_desktop.session.phase_ticks,
                                      ki_desktop.session.attract_cycle % KI_RECORD_CHARACTERS);
    }
}

static void drawAttractMovie(uint16_t *p) {
    if (ki_desktop.session.cabinet) {
        assert(ki_attract_arcade_draw(&attractMedia, ki_desktop.session.attract_cycle,
                                      ki_desktop.session.phase_ticks, p));
        if (ki_desktop.session.cabinet_freeplay) {
            ki_attract_home_overlay(&ki_desktop.selection, p, ki_desktop.session.attract_cycle,
                                    ki_desktop.session.phase_ticks);
        } else {
            ki_attract_arcade_overlay(&ki_desktop.selection, p, ki_desktop.session.attract_cycle,
                                      ki_desktop.session.phase_ticks, ki_desktop.session.credits,
                                      ki_session_credit_price(&ki_desktop.session),
                                      ki_session_credit_price(&ki_desktop.session));
        }
    } else {
        assert(ki_attract_media_draw(&attractMedia, ki_desktop.session.attract_cycle,
                                     ki_desktop.session.phase_ticks, p));
    }
}

/* Draws the session's movie phases. Returns false for any other phase. */
static bool drawSessionMovie(uint16_t *p) {
    if (ki_desktop.session.phase == KI_SESSION_ATTRACT_MOVIE) {
        drawAttractMovie(p);
    } else if (ki_desktop.session.phase == KI_SESSION_CREDITS) {
        assert(ki_credits_draw(&endings, &ki_desktop.selection, ki_desktop.session.phase_ticks, p));
    } else if (ki_desktop.session.phase == KI_SESSION_BOSS_MOVIE) {
        assert(ki_boss_draw(&endings, &ki_desktop.selection, ki_desktop.session.boss_movie_kind,
                            ki_desktop.session.phase_ticks, p));
    } else if (ki_desktop.session.phase == KI_SESSION_ENDING_MOVIE) {
        assert(ki_endings_draw(&endings, &ki_desktop.selection, ki_desktop.session.characters[0],
                               ki_desktop.session.phase_ticks, p));
    } else if (ki_desktop.session.phase == KI_SESSION_VICTORY_MOVIE) {
        assert(ki_movies_victory_draw(&victoryMovies,
                                      ki_desktop.session.characters[ki_desktop.session.winner],
                                      ki_desktop.session.phase_ticks, p));
    } else if (ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE ||
               ki_desktop.session.phase == KI_SESSION_MATCH_LOAD) {
        unsigned side = ki_session_fight_side(&ki_desktop.session, 0);
        const unsigned fighters[2] = {ki_desktop.session.characters[side],
                                      ki_desktop.session.characters[side ^ 1]};
        unsigned tick = ki_desktop.session.phase_ticks;
        if (ki_desktop.session.phase == KI_SESSION_MATCH_LOAD) {
            unsigned a = ki_movie_versus_frames(fighters[0]),
                     b = ki_movie_versus_frames(fighters[1]);
            tick = 2 * (a > b ? a : b);
        }
        if (ki_desktop.session.phase == KI_SESSION_VERSUS_MOVIE) {
            tick = ki_session_portrait_tick(&ki_desktop.session);
        }
        assert(ki_movies_draw(&movies, fighters, tick, p));
        ki_selection_versus_overlay(&ki_desktop.selection, p,
                                    ki_session_portrait_logo(&ki_desktop.session), side);
    } else {
        return false;
    }
    return true;
}

static void drawSelectionScreen(uint16_t *p) {
    if (ki_desktop.session.phase == KI_SESSION_LADDER) {
        ki_selection_backdrop_draw(&ki_desktop.selection, p, selectionBackdrop.frame);
        ki_selection_ladder_side_overlay(&ki_desktop.selection, p, ki_desktop.session.opponents,
                                         ki_desktop.session.bout, ki_desktop.session.ladder_scroll,
                                         ki_desktop.session.input_player);
    } else if (ki_desktop.session.phase != KI_SESSION_TITLE) {
        unsigned playerCount = ki_desktop.session.mode == KI_SESSION_ARCADE ? 1 : 2;
        ki_selection_backdrop_draw(&ki_desktop.selection, p, selectionBackdrop.frame);
        ki_selection_side_overlay(&ki_desktop.selection, p, playerCount,
                                  ki_session_fight_side(&ki_desktop.session, 0));
        if (ki_desktop.session.phase == KI_SESSION_SELECT && playerCount == 2) {
            ki_selection_welcome(&ki_desktop.selection, p, ki_desktop.session.welcome_ticks);
        }
        if (ki_desktop.session.phase == KI_SESSION_SELECT ||
            ki_desktop.session.phase == KI_SESSION_CONFIRM) {
            ki_title_break_draw(&titleBreak, p);
        }
    } else {
        ki_selection_art_background(&ki_desktop.selection.art, p);
        ki_selection_text(&ki_desktop.selection, p, "KILLER INSTINCT", 160, 65, 1, 0);
        ki_selection_text(&ki_desktop.selection, p,
                          ki_desktop.session.mode == KI_SESSION_ARCADE ? "ARCADE" : "LOCAL VERSUS",
                          160, 125, 1, 0);
        ki_selection_text(&ki_desktop.selection, p, "UP DOWN CHOOSE", 160, 180, 2, 0);
        ki_selection_text(&ki_desktop.selection, p, "ENTER SELECT", 160, 200, 2, 0);
    }
}

static void drawSessionScreen(uint16_t *p) {
    bool cabinetResult = cabinetResultShown();
    if (ki_desktop.session.phase == KI_SESSION_COMPLETE) {
        memset(p, 0, 320 * 240 * sizeof *p);
    } else if (ki_desktop.session.phase == KI_SESSION_VERSUS_CONTINUE) {
        memcpy(p, recordsBackdrop, sizeof recordsBackdrop);
        ki_cabinet_versus_continue_draw(&ki_desktop.selection, p, ki_desktop.session.phase_ticks,
                                        ki_desktop.session.winner ^ 1);
    } else if (cabinetResult) {
        drawCabinetResult(p);
    } else if (ki_desktop.session.cabinet && ki_desktop.session.phase == KI_SESSION_TITLE) {
        drawCabinetTitle(p);
    } else if (ki_desktop.session.phase == KI_SESSION_INITIALS) {
        drawInitials(p);
    } else if (ki_desktop.session.phase == KI_SESSION_ATTRACT_RECORDS) {
        drawAttractRecords(p);
    } else if (!drawSessionMovie(p)) {
        drawSelectionScreen(p);
    }
}

static void drawDebugBoxes(uint16_t *p) {
    KiDebugPolygon shapes[24];
    unsigned n = ki_combat_debug_state(&ki_desktop.game.combat, &sim, shapes, 24);
    if (n > 24) {
        n = 24;
    }
    for (unsigned i = 0; i < n; ++i) {
        KiDebugPolygon *s = &shapes[i];
        if (s->count < 2 || s->count > 4) {
            continue;
        }
        for (unsigned j = 0; j < s->count; ++j) {
            line(p, s->x[j], s->y[j], s->x[(j + 1) % s->count], s->y[(j + 1) % s->count],
                 s->kind == KI_DEBUG_ATTACK ? 0xf801
                 : s->kind == KI_DEBUG_PUSH ? 0x003f
                                            : 0x07c1);
        }
    }
}

static void drawDemoPrompt(uint16_t *p, KiSurface *surface) {
    if (ki_desktop.session.phase_ticks < KI_SESSION_READY_TICKS) {
        ki_hud_ready_draw(surface, KI_SESSION_READY_TICKS - ki_desktop.session.phase_ticks);
    }
    /* Original font is BGR555; compose a transparent prompt, then convert
     * only its ink pixels into the combat surface's RGBA5551 format. */
    uint16_t prompt[320 * 240] = {0};
    if (ki_desktop.session.cabinet) {
        ki_cabinet_demo_draw(p, ki_desktop.session.phase_ticks,
                             ki_desktop.session.cabinet_freeplay ||
                                 ki_desktop.session.credits >=
                                     ki_session_credit_price(&ki_desktop.session));
    } else if ((ki_desktop.session.phase_ticks / 30) % 2 == 0) {
        ki_selection_text(&ki_desktop.selection, prompt, "PRESS ANY BUTTON", 160, 220, 2, 0);
    }
    for (unsigned i = 0; i < 320 * 240; ++i) {
        if (prompt[i]) {
            unsigned c = prompt[i];
            p[i] = ((c & 31) << 11) | (((c >> 5) & 31) << 6) | (((c >> 10) & 31) << 1) | 1;
        }
    }
}

static void drawFight(uint16_t *p) {
    KiSurface surface = {.buffer = p};
    assert(wideFight() ? ki_stage_compose_wide(p, &ki_desktop.game, draw_actors, NULL)
                       : ki_stage_compose_ground(p, &ki_desktop.game, draw_actors,
                                                 draw_fighter_ground, NULL));
    KiAnnouncerState practiceResult;
    const KiAnnouncerState *comboHud =
        ki_practice_combo_hud(&ki_desktop.practice, &ki_desktop.game, &practiceResult);
    ki_hud_combo_draw_labels(&surface, comboHud, ki_desktop.game.hud.tick,
                             originalGraphics() ? NULL : ki_combo_labels_draw,
                             &enhancedComboLabels);
    if (comboReplay.challenge || ki_desktop.options.sessionEnabled) {
        const KiSession *session = &ki_desktop.session;
        const unsigned hiddenScores =
            ki_desktop_is_arcade() && session->phase != KI_SESSION_ATTRACT_DEMO
                ? ki_desktop.game.combat.cpu_mask
                : 0;
        ki_hud_draw_arcade_clock(&surface, &ki_desktop.game.hud, ki_desktop.game.match_clock,
                                 hiddenScores);
        if (hiddenScores && ki_session_can_join(session, session->input_player, 3)) {
            ki_cabinet_join_draw(p, session->ticks, hiddenScores == 2);
        }
    } else {
        ki_hud_draw(&surface, &ki_desktop.game.hud);
    }
    const KiSession *session = ki_desktop.options.sessionEnabled ? &ki_desktop.session : NULL;
    if (ki_session_timeout_banner_visible(session, &ki_desktop.game)) {
        ki_hud_timeout_draw(&surface);
    }
    if (ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_READY) {
        ki_hud_ready_draw(&surface, KI_SESSION_READY_TICKS - ki_desktop.session.phase_ticks);
    } else if (ki_desktop.game.combat.round_ticks) {
        ki_hud_ready_draw(&surface, ki_desktop.game.combat.round_ticks);
    }
    if (ki_desktop.boxes) {
        drawDebugBoxes(p);
    }
    if (ki_desktop.options.sessionEnabled && ki_desktop.session.phase == KI_SESSION_ATTRACT_DEMO) {
        drawDemoPrompt(p, &surface);
    }
    if (!wideFight()) {
        ki_stage_finish_frame(p, ki_stage_original());
    }
}

static void publishFrame(const uint16_t *p, bool select) {
    ki_desktop.imageWidth = 320;
    ki_desktop.imageHeight = 240;
    for (unsigned i = 0; i < 320 * 240; ++i) {
        unsigned c = p[i], r = select ? (c & 31) : c >> 11,
                 g = select ? ((c >> 5) & 31) : ((c >> 6) & 31),
                 b = select ? ((c >> 10) & 31) : ((c >> 1) & 31);
        ki_desktop.rgba[i * 4] = (r << 3) | (r >> 2);
        ki_desktop.rgba[i * 4 + 1] = (g << 3) | (g >> 2);
        ki_desktop.rgba[i * 4 + 2] = (b << 3) | (b >> 2);
        ki_desktop.rgba[i * 4 + 3] = 255;
    }
}

void ki_desktop_render(void) {
    diagnosticEvent("render");
    uint64_t start = ki_ticks();
    uint16_t *p = pixels[frameIndex];
    bool select = sessionScreenShown();
    if (ki_desktop.localPicker) {
        ki_selection_draw_frame(&pickerArt, p, pickerBackdrop.frame, 2);
    } else if (select) {
        drawSessionScreen(p);
    } else {
        drawFight(p);
    }
    if (select && recordSaveFailure) {
        ki_selection_text(&ki_desktop.selection, p, "RECORDS COULD NOT BE SAVED", 160, 4, 2, 0);
    }
    publishFrame(p, select);
    if (wideFight()) {
        composeWide(p);
    }
    frameIndex ^= 1;
    ++frames;
    unsigned cost = ki_ticks() - start;
    renderCost += cost;
    if (cost > maxRenderCost) {
        maxRenderCost = cost;
    }
}

#ifndef KI_SDL_HOST
CGImageRef ki_desktop_copy_image(const uint8_t *rgba, unsigned width, unsigned height) {
    CGColorSpaceRef color = CGColorSpaceCreateDeviceRGB();
    CGContextRef context =
        CGBitmapContextCreate((void *)rgba, width, height, 8, width * 4, color,
                              kCGImageAlphaNoneSkipLast | kCGBitmapByteOrder32Big);
    CGImageRef result = CGBitmapContextCreateImage(context);
    CGContextRelease(context);
    CGColorSpaceRelease(color);
    return result;
}

#endif

static bool writePng(KiAppPath path, const uint8_t *image, unsigned width, unsigned height) {
#ifdef KI_SDL_HOST
    return ki_sdl_png(path, image, width, height);
#else
    CGImageRef img = ki_desktop_copy_image(image, width, height);
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithCGImage:img];
    CGImageRelease(img);
    NSData *data = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    return [data writeToFile:path atomically:YES];
#endif
}

void ki_desktop_finish(void) {
    ki_audio_finish();
    if (ki_desktop.options.traces.session) {
        fclose(ki_desktop.options.traces.session);
    }
    if (ki_desktop.options.traces.announcer) {
        fclose(ki_desktop.options.traces.announcer);
    }
    if (ki_desktop.options.traces.scene) {
        fclose(ki_desktop.options.traces.scene);
    }
    if (ki_desktop.options.saveState) {
        size_t capacity = ki_stage_save(&ki_desktop.game, NULL, 0);
        uint8_t *data = capacity ? malloc(capacity) : NULL;
        size_t n = data ? ki_stage_save(&ki_desktop.game, data, capacity) : 0;
#ifdef KI_SDL_HOST
        if (!n || !ki_sdl_write(ki_desktop.options.saveState, data, n)) {
#else
        if (!n || ![[NSData dataWithBytes:data length:n] writeToFile:ki_desktop.options.saveState
                                                          atomically:YES]) {
#endif
            free(data);
            fprintf(stderr, "Cannot save state\n");
            exit(2);
        }
        free(data);
    }
    if (ki_desktop.options.traces.state) {
        fclose(ki_desktop.options.traces.state);
    }
    if (ki_desktop.options.traces.core_state) {
        fclose(ki_desktop.options.traces.core_state);
    }
    if (ki_desktop.options.snapshot) {
        if (!writePng(ki_desktop.options.snapshot, ki_desktop.rgba, ki_desktop.imageWidth,
                      ki_desktop.imageHeight)) {
            fprintf(stderr, "Cannot write snapshot\n");
            exit(2);
        }
    }
    uint64_t peakRss = ki_desktop_peak_rss_bytes();
    fprintf(stderr,
            "MAC_RESULT ticks=%u frames=%u tick_mean_us=%.3f tick_max_us=%u render_mean_us=%.3f "
            "render_max_us=%u elapsed_us=%llu peak_rss_bytes=%llu hits=%u,%u effects_peak=%u "
            "errors=%u,%u,%u\n",
            sim.tick, frames, ki_desktop.totalTicks ? (double)tickCost / ki_desktop.totalTicks : 0,
            maxTickCost, frames ? (double)renderCost / frames : 0, maxRenderCost,
            (unsigned long long)(ki_ticks() - started), (unsigned long long)peakRss,
            ki_desktop.game.combat.players[0].hits, ki_desktop.game.combat.players[1].hits,
            ki_desktop.game.effects.peak, ki_desktop.game.combat.players[0].error,
            ki_desktop.game.combat.players[1].error, ki_desktop.game.effects.errors);
    if (ki_desktop.options.aiTrace && ki_desktop.options.aiTrace != stderr) {
        fclose(ki_desktop.options.aiTrace);
        ki_desktop.options.aiTrace = NULL;
    }
    if (ki_desktop.options.traces.particle) {
        fclose(ki_desktop.options.traces.particle);
    }
    if (ki_desktop.options.particleReference &&
        ki_desktop.options.particleRandomIndex < ki_desktop.options.particleRandomCount &&
        ki_desktop.options.particleRandomTicks[ki_desktop.options.particleRandomIndex] <=
            sim.tick) {
        fprintf(stderr, "Unconsumed particle RNG outputs\n");
        exit(2);
    }
    if (ki_desktop.options.traces.projectile) {
        fclose(ki_desktop.options.traces.projectile);
    }
    if (ki_desktop.options.traces.game) {
        fclose(ki_desktop.options.traces.game);
    }
    if (ki_desktop.options.replay) {
        fclose(ki_desktop.options.replay);
    }
    ki_diagnostics_clean_finish();
}

#ifdef KI_SDL_HOST
static bool ki_sdl_load_stage(const char *path, KiGame *g) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        return false;
    }
    bool ok = !fseek(f, 0, SEEK_END);
    long n = ok ? ftell(f) : 0;
    rewind(f);
    if (n <= 0 || n > 8 * 1024 * 1024) {
        fclose(f);
        return false;
    }
    void *data = malloc(n);
    ok = data && fread(data, 1, n, f) == (size_t)n;
    fclose(f);
    if (ok) {
        ok = ki_stage_load(g, data, n);
    }
    free(data);
    return ok;
}
#endif

/* Reads the presentation preset, viewport, stages and gameplay. Returns an exit status. */
static int loadPresentation(void) {
#ifdef KI_SDL_HOST
    const char *resources = ki_sdl_resources();
    if (!ki_sdl_settings_init(resources, ki_desktop.options.presentationPreset,
                              ki_desktop.options.viewport, ki_desktop.options.stages,
                              ki_desktop.options.gameplay)) {
        return 2;
    }
#else
    NSError *presentationError = nil;
    NSString *presetDirectory =
        [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"presentation/presets"];
    ki_desktop.presentationSettings =
        [[KiPresentationSettings alloc] initWithDirectory:presetDirectory error:&presentationError];
    if (!ki_desktop.presentationSettings ||
        ![ki_desktop.presentationSettings
            selectPreset:ki_desktop.options.presentationPreset ?: @"original"
                   error:&presentationError]) {
        fprintf(stderr, "Presentation configuration error: %s\n",
                presentationError.localizedDescription.UTF8String);
        return 2;
    }
    if (ki_desktop.options.viewport &&
        ![ki_desktop.presentationSettings selectViewport:ki_desktop.options.viewport
                                                   error:&presentationError]) {
        fprintf(stderr, "Viewport configuration error: %s\n",
                presentationError.localizedDescription.UTF8String);
        return 2;
    }
    if (ki_desktop.options.stages &&
        ![ki_desktop.presentationSettings selectStages:ki_desktop.options.stages
                                                 error:&presentationError]) {
        fprintf(stderr, "Stages configuration error: %s\n",
                presentationError.localizedDescription.UTF8String);
        return 2;
    }
    if (ki_desktop.options.gameplay &&
        ![ki_desktop.presentationSettings selectGameplay:ki_desktop.options.gameplay
                                                   error:&presentationError]) {
        fprintf(stderr, "Gameplay configuration error: %s\n",
                presentationError.localizedDescription.UTF8String);
        return 2;
    }
#endif
    return 0;
}

static int openAssets(void) {
#ifdef KI_SDL_HOST
    if (!ki_desktop.options.assets) {
        ki_desktop.options.assets = ki_sdl_assets();
    }
    if (SDL_Init(SDL_INIT_TIMER | SDL_INIT_AUDIO |
                 (ki_desktop.options.headless ? 0 : SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER))) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 2;
    }
#else
    if (!ki_desktop.options.assets) {
        ki_desktop.options.assets =
            [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"assets"];
    }
#endif
    return 0;
}

#ifndef KI_SDL_HOST
static int loadMusicPacks(void) {
    for (NSString *pack in ki_desktop.presentationSettings.musicPacks) {
        for (NSString *cue in ki_desktop.presentationSettings.musicPacks[pack]) {
            NSDictionary *track = ki_desktop.presentationSettings.musicPacks[pack][cue];
            NSDictionary *loop = track[@"loop"] == NSNull.null ? nil : track[@"loop"];
            const char *path = [track[@"path"] fileSystemRepresentation];
            unsigned first = [loop[@"start_frame"] unsignedIntValue],
                     last = [loop[@"end_frame"] unsignedIntValue];
            double gain = [track[@"gain_db"] doubleValue];
            bool loaded;
            if ([cue isEqual:@"music.credits"]) {
                loaded = ki_audio_load_pack_credits_music(pack.UTF8String, path, first, last, gain);
            } else if ([cue isEqual:@"music.humiliation"]) {
                loaded =
                    ki_audio_load_pack_humiliation_music(pack.UTF8String, path, first, last, gain);
            } else if ([cue isEqual:@"music.selection"]) {
                loaded =
                    ki_audio_load_pack_music(pack.UTF8String, NULL, 0, path, first, last, gain);
            } else {
                NSArray<NSString *> *parts = [cue componentsSeparatedByString:@"."];
                loaded = ki_audio_load_pack_music(pack.UTF8String, parts[2].UTF8String,
                                                  [[parts[3] substringFromIndex:4] intValue], path,
                                                  first, last, gain);
            }
            if (!loaded) {
                fprintf(stderr, "Cannot load music PCM cue %s\n", cue.UTF8String);
                ki_audio_finish();
                return 2;
            }
        }
    }
    return 0;
}

static int loadVoicePacks(void) {
    for (NSString *pack in ki_desktop.presentationSettings.voicePacks) {
        for (NSString *cue in ki_desktop.presentationSettings.voicePacks[pack]) {
            NSDictionary *track = ki_desktop.presentationSettings.voicePacks[pack][cue];
            for (NSDictionary *variant in track[@"variants"] ?: @[ track ]) {
                if (!ki_audio_load_pack_voice(pack.UTF8String, cue.UTF8String,
                                              [variant[@"path"] fileSystemRepresentation],
                                              [variant[@"gain_db"] doubleValue])) {
                    fprintf(stderr, "Cannot load voice PCM cue %s\n", cue.UTF8String);
                    ki_audio_finish();
                    return 2;
                }
            }
        }
    }
    return 0;
}

static int loadComboLabels(void) {
    for (NSString *pack in ki_desktop.presentationSettings.graphicsPacks) {
        NSDictionary *labels = ki_desktop.presentationSettings.graphicsPacks[pack];
        if (!ki_combo_labels_load(&enhancedComboLabels,
                                  [labels[@"combo.crazy"][@"path"] fileSystemRepresentation],
                                  [labels[@"combo.godlike"][@"path"] fileSystemRepresentation])) {
            fprintf(stderr, "Cannot load Enhanced combo labels\n");
            ki_audio_finish();
            return 2;
        }
    }
    return 0;
}
#endif

/* Loads the selected presentation's music, voices and combo labels. */
static int loadPresentationMedia(void) {
#ifdef KI_SDL_HOST
    if (!ki_sdl_settings_load(&enhancedComboLabels, ki_desktop.audioEnabled)) {
        ki_audio_finish();
        return 2;
    }
    return 0;
#else
    if (ki_desktop.audioEnabled) {
        int status = loadMusicPacks();
        if (!status) {
            status = loadVoicePacks();
        }
        if (status) {
            return status;
        }
    }
    return loadComboLabels();
#endif
}

static int startAudio(void) {
    ki_audio_announcer_context(&ki_desktop.game.combat.announcer);
    if (ki_desktop.options.replay) {
        ki_audio_voice_seed(0x4b49564f); // Stable presentation takes for replay comparisons.
    }
#ifndef KI_SDL_HOST
    if (ki_desktop.audioEnabled &&
        !ki_audio_select_voice_pack(
            [ki_desktop.presentationSettings.selections[@"voices"] UTF8String])) {
        fprintf(stderr, "Cannot activate selected voice pack\n");
        ki_audio_finish();
        return 2;
    }
    if (ki_desktop.audioEnabled &&
        !ki_audio_select_music_pack(
            [ki_desktop.presentationSettings.selections[@"music"] UTF8String])) {
        fprintf(stderr, "Cannot activate selected music pack\n");
        ki_audio_finish();
        return 2;
    }
#endif
    return 0;
}

static void startSession(void) {
    initDesktopSession(ki_desktop.options.selectedCharacters[0],
                       ki_desktop.options.selectedCharacters[1]);
    if (ki_desktop_is_arcade()) {
        ki_desktop_begin_arcade_run();
    }
    /* Live Enhanced runs vary their stage pools; replay/test draws stay pinned.
     * Stage choices use a separate stream from ladder and combat randomness. */
    if (ki_desktop.options.stageSeedSet) {
        ki_desktop.session.stage_rng = ki_desktop.options.stageSeed;
    } else if (!ki_desktop.options.replay && !ki_desktop.options.headless &&
               !ki_desktop.options.windowTest) {
        ki_desktop.session.stage_rng = ki_desktop_random_seed() ?: 0x4b495354u;
    }
    /* Diagnostics use no personal data unless an explicit private file is supplied. */
    if (ki_desktop.options.sessionEnabled && true &&
        (ki_desktop.options.recordsFile ||
         (!ki_desktop.options.headless && !ki_desktop.options.windowTest &&
          !ki_desktop.options.replay))) {
        ki_desktop_ensure_cabinet_records();
        ki_desktop.session.records = &ki_desktop.cabinetRecords;
    }
    if (ki_desktop.options.versusRequested) {
        ki_desktop.session.mode = KI_SESSION_VERSUS;
    }
    ki_desktop.session.cabinet = ki_desktop.options.cabinet;
    if (ki_desktop.options.sessionEnabled && true &&
        (ki_desktop.options.attractRequested || ki_desktop.options.cabinet ||
         (!ki_desktop.options.headless && !ki_desktop.options.windowTest &&
          !ki_desktop.options.replay && !ki_desktop.options.versusRequested &&
          !ki_desktop.options.endingPreview && ki_desktop.options.bossPreview < 0))) {
        ki_session_start_attract(&ki_desktop.session);
    }
    /* The immutable original palette bank also serves scripted projectiles in lab mode. */
    int artBytes = 0, uiBytes = 0;
    void *art = ki_asset_load("/selection-art.bin", &artBytes),
         *ui = ki_asset_load("/selection-ui.bin", &uiBytes);
    assert(ki_selection_init(&ki_desktop.selection, art, artBytes, ui, uiBytes));
    ki_fighters_source_palettes(ki_desktop.selection.palettes, 67);
    ki_session_set_enhanced(&ki_desktop.session, ki_desktop_enhanced_gameplay());
    if (ki_desktop.options.sessionEnabled) {
        ki_desktop_ensure_session_media();
        ki_selection_feedback(&ki_desktop.selection, ki_desktop.session.palettes,
                              ki_desktop.session.confirmed);
        ki_selection_step(&ki_desktop.selection, &ki_desktop.session);
    }
}

static void startPreviews(void) {
    if (ki_desktop.audioEnabled && ki_session_attract(&ki_desktop.session)) {
        /* Boot has no selection-to-movie transition tick. Emit frame-zero
         * original cues here once, before the first movie tick advances. */
        KiSoundEvent stop = {.direct = 1};
        ki_audio_event(NULL, &stop);
        if (ki_desktop.session.cabinet) {
            ki_attract_arcade_events(&attractMedia, ki_desktop.session.attract_cycle, 0, 0,
                                     ki_audio_event, NULL);
        } else {
            ki_attract_media_events(&attractMedia, ki_desktop.session.attract_cycle, 0, 0,
                                    ki_audio_event, NULL);
        }
    }
    if (ki_desktop.options.bossPreview >= 0) {
        ki_desktop.session.phase = KI_SESSION_BOSS_MOVIE;
        ki_desktop.session.phase_ticks = 0;
        ki_desktop.session.bout = 11;
        ki_desktop.session.winner = 0;
        ki_desktop.session.boss_movie_kind = ki_desktop.options.bossPreview;
        fprintf(stderr,
                "REFERENCE: native boss movie preview; no combat or whole-flow acceptance\n");
        if (ki_desktop.audioEnabled) {
            ki_boss_events(&endings, ki_desktop.options.bossPreview, 0, 0, ki_audio_event, NULL);
        }
    }
    if (ki_desktop.options.endingPreview) {
        ki_desktop.session.characters[0] = ki_desktop.options.selectedCharacters[0];
        ki_desktop.session.phase = KI_SESSION_ENDING_MOVIE;
        ki_desktop.session.phase_ticks = 0;
        ki_desktop.session.bout = 11;
        ki_desktop.session.winner = 0;
        fprintf(stderr, "REFERENCE: native ending preview; no final-boss outcome or whole-flow "
                        "acceptance\n");
        if (ki_desktop.audioEnabled) {
            ki_endings_events(&endings, ki_desktop.session.characters[0], 0, 0, ki_audio_event,
                              NULL);
        }
    }
}

/* Brings the host in line with a game that ki_stage_load just replaced. */
static void adoptLoadedGame(void) {
    ki_desktop.easyComboBreakers = ki_desktop.game.combat.easy_combo_breakers;
    ki_desktop.bugFixes = ki_desktop.game.combat.bug_fixes;
    ki_desktop.arcadeBreakerFrequency = ki_desktop.game.combat.cpu_breaker_frequency;
    syncAudioContexts();
    ki_audio_reset(ki_stage_music(), false);
    for (unsigned p = 0; p < 2; ++p) {
        ki_desktop.previous[p] = ki_desktop.held[p] = ki_desktop.game.previous_held[p];
        ki_desktop.options.selectedCharacters[p] = ki_desktop.game.hud.players[p].character;
    }
    ki_fighters_present(&ki_desktop.game);
}

/* Developer checkpoints. The file is this header, then a ki_stage_save state.
 * It covers Practice and the lab, which own no session state. */
enum { CHECKPOINT_MAGIC = 0x4b434b31, CHECKPOINT_MAX_BYTES = 8 * 1024 * 1024 };

typedef struct {
    uint32_t magic, header_bytes, state_bytes;
    uint32_t palettes[2];
    uint8_t palettes_selected, reserved, boxes, reserved2;
    KiPractice practice;
} CheckpointHeader;

static bool checkpointPath(char *path, size_t size, const char *name) {
    int n = snprintf(path, size, "%s/%s", ki_desktop.options.checkpoint, name);
    return n > 0 && (size_t)n < size;
}

/* True once when the named marker file existed; the marker is consumed. */
static bool checkpointMarker(const char *name) {
    char path[1024];
    return ki_desktop.options.checkpoint && checkpointPath(path, sizeof path, name) &&
           !remove(path);
}

static void checkpointStatus(const char *result) {
    char path[1024];
    fprintf(stderr, "CHECKPOINT %s stage=%s tick=%u\n", result, ki_stage_key(), sim.tick);
    FILE *f = checkpointPath(path, sizeof path, "status") ? fopen(path, "w") : NULL;
    if (f) {
        fprintf(f, "%s stage=%s tick=%u practice=%u\n", result, ki_stage_key(), sim.tick,
                ki_desktop.practice.active);
        fclose(f);
    }
}

static const char *checkpointSave(void) {
    if (ki_desktop.options.sessionEnabled || ki_desktop.localPicker || comboReplay.challenge) {
        return "unsupported-here";
    }
    char path[1024], image[1024];
    if (!checkpointPath(path, sizeof path, "state") ||
        !checkpointPath(image, sizeof image, "image.png")) {
        return "save-failed";
    }
    size_t size = ki_stage_save(&ki_desktop.game, NULL, 0);
    uint8_t *data = size ? malloc(size) : NULL;
    bool ok = data && ki_stage_save(&ki_desktop.game, data, size) == size;
    CheckpointHeader header;
    memset(&header, 0, sizeof header);
    header.magic = CHECKPOINT_MAGIC;
    header.header_bytes = sizeof header;
    header.state_bytes = (uint32_t)size;
    header.palettes[0] = localPalettes[0];
    header.palettes[1] = localPalettes[1];
    header.palettes_selected = localPalettesSelected;
    header.boxes = ki_desktop.boxes;
    header.practice = ki_desktop.practice;
    FILE *f = ok ? fopen(path, "wb") : NULL;
    ok = f && fwrite(&header, sizeof header, 1, f) == 1 && fwrite(data, 1, size, f) == size;
    if (f && fclose(f)) {
        ok = false;
    }
    free(data);
    if (!ok) {
        return "save-failed";
    }
    ki_desktop_render();
#ifdef KI_SDL_HOST
    ok = writePng(image, ki_desktop.rgba, ki_desktop.imageWidth, ki_desktop.imageHeight);
#else
    ok = writePng(@(image), ki_desktop.rgba, ki_desktop.imageWidth, ki_desktop.imageHeight);
#endif
    return ok ? "saved" : "image-failed";
}

void ki_desktop_checkpoint_poll(void) {
    if (checkpointMarker("request")) {
        checkpointStatus(checkpointSave());
    }
}

/* Opens the saved fight as the Practice picker would, then holds it still. */
static bool checkpointResume(void) {
    char path[1024];
    CheckpointHeader header;
    FILE *f = checkpointPath(path, sizeof path, "state") ? fopen(path, "rb") : NULL;
    if (!f) {
        return false;
    }
    uint8_t *data = NULL;
    bool ok = fread(&header, sizeof header, 1, f) == 1 && header.magic == CHECKPOINT_MAGIC &&
              header.header_bytes == sizeof header && header.state_bytes &&
              header.state_bytes <= CHECKPOINT_MAX_BYTES && header.palettes[0] < 6 &&
              header.palettes[1] < 6 && (data = malloc(header.state_bytes)) != NULL &&
              fread(data, 1, header.state_bytes, f) == header.state_bytes && fgetc(f) == EOF;
    fclose(f);
    ok = ok && ki_stage_load(&ki_desktop.game, data, header.state_bytes);
    free(data);
    if (!ok) {
        return false;
    }
    ki_desktop.options.sessionEnabled = false;
    ki_desktop.options.cabinet = ki_desktop.session.cabinet = false;
    ki_desktop.options.demo = false;
    ki_desktop.practice = header.practice;
    ki_desktop.boxes = header.boxes;
    localPalettes[0] = header.palettes[0];
    localPalettes[1] = header.palettes[1];
    localPalettesSelected = header.palettes_selected;
    ki_desktop.manualStage = (unsigned)ki_stage_index(ki_stage_key());
    adoptLoadedGame();
    if (localPalettesSelected) {
        applyFighterPalettes(localPalettes);
    }
    checkpointHold = true;
    return true;
}

static int loadStartState(void) {
#ifdef KI_SDL_HOST
    if (!ki_sdl_load_stage(ki_desktop.options.loadState, &ki_desktop.game)) {
#else
    NSData *data = [NSData dataWithContentsOfFile:ki_desktop.options.loadState];
    if (!data || !ki_stage_load(&ki_desktop.game, data.bytes, data.length)) {
#endif
        fprintf(stderr, "Invalid or incompatible state\n");
        return 2;
    }
    adoptLoadedGame();
    if (ki_desktop.options.limit <= sim.tick) {
        fprintf(stderr, "--ticks must exceed loaded tick\n");
        return 2;
    }
    return 0;
}

static int runHeadless(void) {
    while ((ki_desktop.options.sessionEnabled ? ki_desktop.session.ticks : sim.tick) <
           ki_desktop.options.limit) {
        ki_desktop_tick();
        if ((ki_desktop_cpu_driven() || ki_desktop_cabinet_demo()) &&
            ki_desktop_current_cpu()->stopped) {
            ki_desktop_render();
            ki_desktop_finish();
            return 2;
        }
        unsigned clock = ki_desktop.options.sessionEnabled ? ki_desktop.session.ticks : sim.tick;
        if (clock % ki_desktop.options.renderEvery == 0 || clock == ki_desktop.options.limit) {
            ki_desktop_render();
        }
    }
    ki_desktop_finish();
    return 0;
}

/* Saved controls apply to play in a window. Scripted runs keep the defaults. */
static void loadControls(void) {
    unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS];
    ki_desktop_host_default_keys(keys);
    ki_controls_default(&ki_desktop.controls, keys);
    if (ki_desktop.options.headless || ki_desktop.options.windowTest || ki_desktop.options.replay) {
        return;
    }
    char text[KI_CONTROLS_FILE_BYTES];
    size_t size;
    if (ki_desktop_host_read_controls(text, sizeof text, &size) &&
        !ki_controls_parse(&ki_desktop.controls, text, size, KI_DESKTOP_KEY_COUNT)) {
        fprintf(stderr, "CONTROLS invalid saved controls file; using defaults\n");
    }
}

void ki_desktop_save_controls(void) {
    char text[KI_CONTROLS_FILE_BYTES];
    size_t size = ki_controls_format(&ki_desktop.controls, text, sizeof text);
    if (!size || !ki_desktop_host_write_controls(text, size)) {
        fprintf(stderr, "CONTROLS could not save the controls file\n");
    }
}

void ki_desktop_restore_controls(unsigned player) {
    unsigned keys[KI_CONTROL_PLAYERS][KI_CONTROL_ACTIONS];
    ki_desktop_host_default_keys(keys);
    ki_controls_default_player(&ki_desktop.controls, player, keys);
    ki_desktop_save_controls();
}

int ki_desktop_run(int argc, const char **argv) {
    ki_desktop.imageWidth = 320;
    ki_desktop.imageHeight = 240;
    ki_desktop.arcadeDifficultySetting = KI_ARCADE_DIFFICULTY_MEDIUM;
    ki_desktop.arcadeBreakerFrequency = KI_CPU_BREAKERS_ARCADE;
    ki_desktop.practice.auto_refresh = true;
    ki_diagnostics_start(argc, argv);
    diagnosticEvent("startup");
    int status = ki_app_options_parse(&ki_desktop.options, argc, argv);
    if (status) {
        return status;
    }
    if (ki_desktop.options.arcadeDifficultySet) {
        ki_desktop.arcadeDifficultySetting = (uint8_t)ki_desktop.options.arcadeDifficulty;
    }
    loadControls();
    if (!ki_desktop.options.headless && !ki_desktop.options.windowTest &&
        !ki_desktop.options.replay) {
        loadBugFixes();
    }
    if ((status = loadPresentation())) {
        return status;
    }
    ki_desktop_log_presentation();
    if ((status = openAssets())) {
        return status;
    }
    ki_asset_root(KI_CPATH(ki_desktop.options.assets));
    ki_stage_find_packs();
    if (ki_desktop.options.stage >= ki_stage_count()) {
        fprintf(stderr, "The KI2 stage pack is not installed; using the first stage.\n");
        ki_desktop.options.stage = 0;
    }
    ki_desktop.manualStage = ki_desktop.options.stage;
    ki_desktop_select_stage(ki_desktop.options.stage);
    if (ki_desktop.options.stageCheck) {
        ki_stage_check();
        return 0;
    }
    ki_fighters_init();
    ki_hud_init();
    ki_hud_combo_init();
    int promptBytes;
    void *promptData = ki_asset_load("/cabinet-prompts.bin", &promptBytes);
    assert(ki_cabinet_prompts_init(promptData, promptBytes));
    ki_hit_effects_init();
    ki_desktop.audioEnabled = (!ki_desktop.options.headless && !ki_desktop.options.mute) ||
                              ki_desktop.options.audioWave || ki_desktop.options.audioLog;
    if (ki_desktop.audioEnabled &&
        !ki_audio_init(KI_CPATH(ki_desktop.options.assets),
                       !ki_desktop.options.headless && !ki_desktop.options.mute,
                       ki_desktop.options.audioWave, ki_desktop.options.audioLog)) {
        ki_audio_finish();
        return 2;
    }
    if (ki_desktop.audioEnabled && ki_desktop.options.loadState) {
        fprintf(stderr, "AUDIO: gameplay checkpoint restored; sound restarts, exact audio "
                        "checkpoint restore is not implemented\n");
    }
    if ((status = loadPresentationMedia()) || (status = startAudio())) {
        return status;
    }
    startSession();
    ki_desktop_reset();
    startPreviews();
    if (ki_desktop.options.loadState && (status = loadStartState())) {
        return status;
    }
    if (checkpointMarker("resume")) {
        checkpointStatus(checkpointResume() ? "resumed" : "resume-failed");
    }
    ki_app_trace_game_header(ki_desktop.options.traces.game);
    started = ki_ticks();
    if (ki_desktop.options.headless) {
        return runHeadless();
    }
    return ki_desktop_run_window();
}
