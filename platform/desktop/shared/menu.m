#include "menu.h"
#include "menu_style.h"
#include "runtime/bug_fixes.h"
#include "ui_canvas.h"
#include "runtime/fmv_viewer.h"
#include "platform/desktop/game/desktop_stages.h"
#include "platform/desktop/shared/sound_test.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ki_platform.h"
#ifdef KI_SDL_HOST
#include "platform/desktop/shared/sdl/settings.h"
#endif

typedef enum {
    Closed,
    Root,
    Picker,
    Options,
    Gameplay,
    BugFixes,
    Controls,
    Presentation,
    Mode,
    StageGroups,
    StageList,
    Training,
    P2Health,
    Moves,
    ComboChallenges,
    FighterCombos,
    ComboWatch,
    Extras,
    Debug
} Page;

typedef enum {
    ReadOnly,
    Resume,
    OpenMode,
    OpenStage,
    OpenOptions,
    SelectFighters,
    CancelPicker,
    ToggleFullscreen,
    OpenLogs,
    SelectArcade,
    SelectPractice,
    QuitFight,
    StageGroup,
    JumpStage,
    OpenTraining,
    OpenMoves,
    OpenComboChallenges,
    OpenFighterCombos,
    WatchCombo,
    ResetPractice,
    OpenHealth,
    SetHealth,
    SetHealthBar, /* Left and Right change its percentage. */
    ChangeRefill,
    ChangeClock,
    ChangeDifficulty,
    ChangeAiBreakerFrequency,
    ChangeComboBreakers,
    OpenGameplay,
    OpenBugFixes,
    ToggleBugFix,
    OpenBugFixDetails,
    ToggleBilinearFiltering,
    OpenControls,
    ChangeControlsPlayer,
    AssignControl,
    RestoreControls,
    OpenPresentation,
    ChangePresentation,
    ApplyPresentation,
    OpenExtras,
    ToggleFighterMovies
} Action;

typedef struct {
    const char *title, *value;
    Action action;
    int argument;
    const char *value2; /* Configure Controls' controller column. */
} Row;

enum { MenuLeft = 24, Header = 31, Footer = 27, MaxRows = 96 };

enum { Preset, Music, Voices, Graphics, Viewport, Stages, GameplaySetting };

/* Configure Controls: the player shown and the action waiting for a press. */
enum { KeyColumn = 92, PadColumn = 200, NoCapture = -1 };

static unsigned controlsPlayer;
static int captureAction = NoCapture;

static const char *const categories[] = {"preset",   "music",  "voices",  "graphics",
                                         "viewport", "stages", "gameplay"};
static const char *const difficultyNames[KI_ARCADE_DIFFICULTY_COUNT] = {
    "Extra Easy", "Easy", "Medium", "Hard", "Extra Hard"};
static const char *const aiBreakerNames[KI_CPU_BREAKERS_COUNT] = {
    [KI_CPU_BREAKERS_ARCADE] = "Arcade",
    [KI_CPU_BREAKERS_REDUCED] = "Reduced",
    [KI_CPU_BREAKERS_OFF] = "Off"};
static Page page;
static unsigned cursor, first;
static unsigned moveFighter;
/* The move list shows one section of moveFighter's moves per page, as on the N64. */
static unsigned movePage;

static unsigned healthPercent[KI_P2_LIFE_BARS] = {100, 100};
static unsigned gameplayOptionsRow, bugFixesGameplayRow;
static bool bugFixDetailsOpen;
static bool ki2Stages, liveBackdrop, presentationPreview;
static uint64_t slowdownEnd;
static KiFmvMenu fmvMenu;
static KiFmvTransport fmvTransport;
static bool playingFmv;
static double fmvClock;
static double extrasMusicClock;
static bool extrasFromTitle, fmvEyedolEnding, unlockFighterMovies;
static unsigned comboFighterRow, comboRow;
static double comboClock;
static KiFmvTransport comboTransport;
static void returnToComboCatalog(void);

static unsigned fmvClears(void) {
    return unlockFighterMovies ? KI_RECORD_ARCADE_CLEAR_MASK
                               : ki_desktop.cabinetRecords.arcade_clears;
}
#ifndef KI_SDL_HOST
static KiPresentationSettings *draft;
#endif

bool ki_desktop_menu_active(void) {
    return page != Closed;
}

bool ki_desktop_combo_watching(void) {
    return page == ComboWatch;
}

bool ki_desktop_fmv_playing(void) {
    return playingFmv;
}

static void stopFmv(void) {
    if (!playingFmv) {
        return;
    }
    ki_audio_pause(true);
    ki_desktop_fmv_stop_sound();
    playingFmv = false;
    if (extrasFromTitle) {
        const KiSoundEvent title = {
            .tick = ki_desktop.session.ticks, .source = 0x88022e6c, .value = 9, .direct = 1};
        ki_audio_event(NULL, &title);
        extrasMusicClock = 0;
    }
}

static KiFmvPicture desktopFmvPicture(void *context, unsigned tick) {
    const KiFmvMenu *menu = context;
    return ki_fmv_picture(ki_fmv_menu_clip(menu), menu->character, tick);
}

static void stepFmv(unsigned direction) {
    const unsigned duration = ki_fmv_duration(ki_fmv_menu_clip(&fmvMenu), fmvMenu.character);
    ki_fmv_step(&fmvTransport, duration, direction == KI_FMV_HOLD_RIGHT, desktopFmvPicture,
                &fmvMenu);
    fmvClock = 0;
}

static void tickFmv(double delta, bool active, unsigned held) {
    const unsigned direction =
        ki_fmv_repeat(&fmvTransport, active ? held : 0, delta * KI_ARCADE_HZ);
    if (direction) {
        stepFmv(direction);
    }
    if (!active || fmvTransport.paused) {
        ki_audio_pause(true);
        return;
    }
    ki_audio_pause(false);
    fmvClock += delta;
    const unsigned clip = ki_fmv_menu_clip(&fmvMenu);
    const unsigned duration = ki_fmv_duration(clip, fmvMenu.character);
    while (fmvClock >= 1.0 / KI_ARCADE_HZ) {
        fmvClock -= 1.0 / KI_ARCADE_HZ;
        if (fmvTransport.next_tick == duration) {
            if (!fmvTransport.loop) {
                stopFmv();
                break;
            }
            ki_desktop_fmv_stop_sound();
            fmvTransport.next_tick = 0;
        }
        ki_desktop_fmv_audio(clip, fmvMenu.character, fmvTransport.next_tick++);
    }
}

static bool fightBackdrop(void) {
    return !ki_desktop.localPicker && !ki_desktop.options.demo &&
           (!ki_desktop.options.sessionEnabled || ki_desktop.session.phase == KI_SESSION_READY ||
            ki_desktop.session.phase == KI_SESSION_FIGHT);
}

bool ki_desktop_menu_can_pause(unsigned player) {
    if (ki_desktop_menu_active()) {
        return liveBackdrop;
    }
    return !ki_desktop.options.windowTest && !ki_desktop.options.replay && fightBackdrop() &&
           !(ki_desktop_is_arcade() && ki_desktop_current_cpu()->stopped) &&
           !(ki_desktop.options.sessionEnabled &&
             ki_session_can_join(&ki_desktop.session, ki_desktop.session.input_player,
                                 1u << player));
}

static void show(Page next) {
    page = next;
    cursor = first = 0;
    bugFixDetailsOpen = false;
    /* Leaving Configure Controls ends any wait for a key. */
    captureAction = NoCapture;
}

double ki_desktop_menu_slow_delta(double delta, bool active, unsigned held) {
    if (page == ComboWatch) {
        const KiComboReplay *replay = ki_desktop_combo_replay();
        const unsigned repeat =
            ki_fmv_repeat(&comboTransport, active ? held : 0, delta * KI_ARCADE_HZ);
        if (repeat) {
            ki_desktop_combo_seek(repeat == KI_FMV_HOLD_RIGHT ? 1 : -1);
        }
        if (!active || comboTransport.paused || replay->failed) {
            ki_audio_pause(true);
            return 0;
        }
        ki_audio_pause(false);
        comboClock += delta;
        bool advanced = false;
        while (comboClock >= 1.0 / KI_ARCADE_HZ) {
            comboClock -= 1.0 / KI_ARCADE_HZ;
            ki_desktop_tick();
            advanced = true;
        }
        if (advanced) {
            ki_desktop_render();
        }
        return 0;
    }
    if (playingFmv) {
        tickFmv(delta, active, held);
        return 0;
    }
    /* Menus over the title keep its music playing. */
    const bool titleMusic = page == Extras ? extrasFromTitle || fmvMenu.page == FMV_SOUND_TEST
                                           : ki_desktop_title_active();
    if (titleMusic && active) {
        ki_audio_pause(false);
        extrasMusicClock += delta;
        while (extrasMusicClock >= 1.0 / KI_ARCADE_HZ) {
            extrasMusicClock -= 1.0 / KI_ARCADE_HZ;
            ki_audio_tick();
        }
        return 0;
    }
    if (!liveBackdrop || !fightBackdrop() || !active) {
        ki_audio_pause(true);
        return 0;
    }
#ifdef KI_SDL_HOST
    if (!slowdownEnd) {
        ki_audio_pause(true);
        return 0;
    }
#endif
    ki_audio_service_pause_cue();
    if (!slowdownEnd) {
        return 0;
    }
    const double remaining = ((double)slowdownEnd - ki_ticks()) / 1000000.0 + delta;
    return remaining > 0 ? (remaining < delta ? remaining : delta) / 15.0 : 0;
}

static const char *choice(unsigned setting) {
#ifdef KI_SDL_HOST
    return setting == Preset ? ki_sdl_preset() : ki_sdl_choice(categories[setting]);
#else
    KiPresentationSettings *settings = draft ?: ki_desktop.presentationSettings;
    return setting == Preset ? settings.preset.UTF8String
                             : [settings.selections[@(categories[setting])] UTF8String];
#endif
}

static const char *displayChoice(unsigned setting) {
    const char *value = choice(setting);
    if (!strcmp(value, "original-4:3")) {
        return "Original 4:3";
    }
    if (!strcmp(value, "flat-16:9-poc")) {
        return "Wide 16:9";
    }
    if (!strcmp(value, "ki-enhanced")) {
        return setting == Voices ? "KI 2013" : "Remastered";
    }
    if (!strcmp(value, "remastered")) {
        return "Remastered";
    }
    if (!strcmp(value, "original")) {
        return "Original";
    }
    if (!strcmp(value, "ki1")) {
        return "KI1";
    }
    if (!strcmp(value, "ki2")) {
        return "KI2";
    }
    if (!strcmp(value, "random")) {
        return "Random";
    }
    if (!strcmp(value, "enhanced")) {
        return "Enhanced";
    }
    if (!strcmp(value, "custom")) {
        return "Custom";
    }
    return value;
}

static void changePresentation(unsigned setting, int direction) {
#ifdef KI_SDL_HOST
    ki_sdl_settings_cycle(setting, direction);
#else
    NSString *current = @(choice(setting));
    NSArray<NSString *> *values;
    if (setting == Preset) {
        values = @[ @"original", @"remastered" ];
    } else if (setting == Viewport) {
        values = @[ @"original-4:3", @"flat-16:9-poc" ];
    } else if (setting == Stages) {
        values = @[ @"ki1", @"ki2", @"random" ];
    } else if (setting == GameplaySetting) {
        values = @[ @"original", @"enhanced" ];
    } else {
        NSDictionary *packs = setting == Music    ? draft.musicPacks
                              : setting == Voices ? draft.voicePacks
                                                  : draft.graphicsPacks;
        values = [@[ @"original" ]
            arrayByAddingObjectsFromArray:[packs.allKeys
                                              sortedArrayUsingSelector:@selector(compare:)]];
    }
    NSUInteger index = [values indexOfObject:current];
    if (index == NSNotFound) {
        index = 0;
    }
    NSString *next = values[(index + values.count + direction) % values.count];
    switch (setting) {
    case Preset:
        [draft selectPreset:next error:NULL];
        break;
    case Music:
        [draft selectMusic:next error:NULL];
        break;
    case Voices:
        [draft selectVoices:next error:NULL];
        break;
    case Graphics:
        [draft selectGraphics:next error:NULL];
        break;
    case Viewport:
        [draft selectViewport:next error:NULL];
        break;
    case Stages:
        [draft selectStages:next error:NULL];
        break;
    case GameplaySetting:
        [draft selectGameplay:next error:NULL];
        break;
    }
#endif
}

static void presentationEvent(const char *event) {
    fprintf(stderr, "%s_PRESENTATION_UI event=%s game_tick=%u session_tick=%u game_hash=%08x\n",
            ki_desktop_host_label(), event, ki_desktop.game.simulation.tick,
            ki_desktop.session.ticks, ki_game_hash(&ki_desktop.game));
}

/* The pause music and slow-motion backdrop carry on under this page. */
static void beginPresentation(bool preview) {
    presentationPreview = preview;
#ifndef KI_SDL_HOST
    draft = [ki_desktop.presentationSettings draft];
#endif
    show(Presentation);
    presentationEvent("open");
}

/* Each change takes effect at once; there is no separate Apply step. */
static void applyPresentation(void) {
    uint32_t before = ki_game_hash(&ki_desktop.game);
#ifdef KI_SDL_HOST
    if (!ki_sdl_settings_apply(ki_desktop.audioEnabled)) {
        abort();
    }
#else
    [ki_desktop.presentationSettings applyDraft:draft];
    if (ki_desktop.audioEnabled && !ki_audio_select_music_pack(choice(Music))) {
        abort();
    }
    if (ki_desktop.audioEnabled && !ki_audio_select_voice_pack(choice(Voices))) {
        abort();
    }
#endif
    ki_desktop_log_presentation();
    assert(before == ki_game_hash(&ki_desktop.game));
    ki_desktop_render();
    presentationEvent("apply");
}

static void finishPresentation(void) {
#ifndef KI_SDL_HOST
    draft = nil;
#endif
    presentationEvent("close");
    show(Options);
}

/* Sound test categories for the music packs, named for the arcade stage music
 * each recording replaces. One lists the recordings of its pack that are
 * loaded, since a pack may be made without some, and shows when any are. */
static const char *const remasteredTitles[] = {
    "Character select", "Mountain Temple", "Industrial Warehouse", "Tiger Shrine", "Altar",
    "Lava Bridge",      "Castle Interior", "Desert Rooftop",       "Canyon",       "Credits"};
static const char *const remasteredCues[] = {
    "music.selection",           "music.stage.glacius.slot0",
    "music.stage.catwalk.slot0", "music.stage.temple.slot0",
    "music.stage.factory.slot0", "music.stage.lava.slot0",
    "music.stage.castle.slot0",  "music.stage.stage8.slot0",
    "music.stage.canyon.slot0",  "music.credits"};

static const struct {
    KiSoundTestSet set;
    const char *pack;
    const char *const *cues;
} soundPacks[] = {
    {{"KI1 Remastered", remasteredTitles, sizeof remasteredTitles / sizeof *remasteredTitles},
     "ki-enhanced",
     remasteredCues},
};

_Static_assert(sizeof remasteredTitles == sizeof remasteredCues, "one cue per title");
#define SOUND_PACKS (sizeof soundPacks / sizeof *soundPacks)
#define SOUND_PACK_ROWS (sizeof remasteredTitles / sizeof *remasteredTitles)
static KiSoundTestSet offeredSets[SOUND_PACKS];
static unsigned offeredPacks[SOUND_PACKS];
static const char *offeredTitles[SOUND_PACKS][SOUND_PACK_ROWS];
static const char *offeredCues[SOUND_PACKS][SOUND_PACK_ROWS];
static KiSoundTestSets soundSets = {.sets = offeredSets};

static void offerSoundSets(void) {
    unsigned count = 0;
    for (unsigned i = 0; ki_desktop.audioEnabled && i < SOUND_PACKS; ++i) {
        unsigned rows = 0;
        for (unsigned row = 0; row < soundPacks[i].set.count && row < SOUND_PACK_ROWS; ++row) {
            if (ki_audio_has_pack_cue(soundPacks[i].pack, soundPacks[i].cues[row])) {
                offeredTitles[count][rows] = soundPacks[i].set.titles[row];
                offeredCues[count][rows++] = soundPacks[i].cues[row];
            }
        }
        if (rows) {
            offeredPacks[count] = i;
            offeredSets[count] = soundPacks[i].set;
            offeredSets[count].titles = offeredTitles[count];
            offeredSets[count++].count = rows;
        }
    }
    soundSets.count = count;
}

static void playSoundTest(void) {
    if (soundSets.set) {
        const unsigned set = soundSets.set - 1;
        ki_audio_preview_pack_cue(soundPacks[offeredPacks[set]].pack,
                                  offeredCues[set][fmvMenu.row]);
        return;
    }
    const KiSoundEvent track = {.value = ki_sound_test_tracks[fmvMenu.row].command, .direct = 1};
    ki_audio_event(NULL, &track);
}

static void leaveSoundTest(void) {
    ki_desktop_fmv_stop_sound();
    ki_audio_use_music_pack(true);
    fmvMenu.sound_playing = false;
    const KiSessionPhase phase = ki_desktop.session.phase;
    if (extrasFromTitle || (ki_desktop.options.sessionEnabled &&
                            (phase == KI_SESSION_SELECT || phase == KI_SESSION_CONFIRM ||
                             phase == KI_SESSION_LADDER))) {
        const KiSoundEvent menuMusic = {.value = 9, .direct = 1};
        ki_audio_event(NULL, &menuMusic);
    }
}

static void closeMenu(void) {
    stopFmv();
    if (page == Extras && fmvMenu.page == FMV_SOUND_TEST) {
        leaveSoundTest();
    }
    if (page == Presentation) {
        finishPresentation();
    }
    show(Closed);
    captureAction = NoCapture;
    slowdownEnd = 0;
    liveBackdrop = false;
    ki_audio_end_pause_cue();
    ki_desktop_clear_menu_input();
}

static bool mayOpen(void) {
    return !ki_desktop.options.windowTest && !ki_desktop.options.replay;
}

static void beginMenu(Page next, bool playPauseCue, unsigned player) {
    ki_desktop_clear_menu_input();
    /* The title's music plays on under its menus. */
    if (!ki_desktop_title_active()) {
        ki_audio_pause(true);
    }
    liveBackdrop = fightBackdrop();
    const unsigned side =
        ki_desktop_is_arcade() ? ki_session_fight_side(&ki_desktop.session, 0) : player;
    moveFighter = ki_desktop.practice.active ? ki_desktop.practice.fighters[0]
                                             : ki_desktop.options.selectedCharacters[side];
    if (playPauseCue && liveBackdrop) {
#ifdef KI_SDL_HOST
        slowdownEnd = ki_ticks() + 2000000;
#endif
        ki_audio_begin_pause_cue();
    }
    show(next);
}

void ki_desktop_menu_toggle(unsigned player) {
    if (ki_desktop_combo_replay()) {
        returnToComboCatalog();
    } else if (ki_desktop_menu_active()) {
        closeMenu();
    } else if (!mayOpen()) {
        return;
    } else if (ki_desktop_title_active()) {
        beginMenu(Options, false, player);
    } else {
        beginMenu(ki_desktop.localPicker ? Picker : Root, true, player);
    }
}

void ki_desktop_menu_debug(void) {
    if (ki_desktop_combo_replay()) {
        return;
    }
    if (page == Debug) {
        closeMenu();
    } else if (page == Closed && mayOpen()) {
        beginMenu(Debug, false, 0);
    }
}

void ki_desktop_menu_options(void) {
    if (!mayOpen() || ki_desktop_combo_replay() || ki_desktop.localPicker || page == Presentation ||
        page == Extras) {
        return;
    }
    if (page == Closed) {
        beginMenu(Options, false, 0);
    } else {
        show(Options);
    }
}

void ki_desktop_menu_preview(void) {
    beginMenu(Options, false, 0);
    beginPresentation(true);
}

static void openExtras(void) {
    extrasFromTitle = page == Closed;
    extrasMusicClock = 0;
    if (extrasFromTitle) {
        beginMenu(Extras, false, 0);
    } else {
        slowdownEnd = 0;
        ki_audio_end_pause_cue();
        show(Extras);
    }
    ki_desktop_ensure_session_media();
    ki_desktop_ensure_cabinet_records();
    fmvEyedolEnding = ki_desktop_fmv_has_eyedol_ending();
    fmvMenu.eyedol_victory = ki_desktop.session.eyedol_victory_available;
    fmvMenu.page = FMV_EXTRAS;
    fmvMenu.row = 0;
    fmvMenu.sound_playing = false;
}

static void extrasCommand(KiMenuCommand command) {
    if (playingFmv) {
        if (command == KI_MENU_BACK) {
            stopFmv();
        } else if (command == KI_MENU_SELECT) {
            fmvTransport.paused = !fmvTransport.paused;
            fmvTransport.held_direction = 0;
            if (fmvTransport.paused) {
                ki_audio_pause(true);
            }
        } else if (command == KI_MENU_LOOP || command == KI_MENU_DOWN) {
            fmvTransport.loop = !fmvTransport.loop;
        } else if (command == KI_MENU_LEFT || command == KI_MENU_RIGHT) {
            const unsigned direction =
                command == KI_MENU_RIGHT ? KI_FMV_HOLD_RIGHT : KI_FMV_HOLD_LEFT;
            ki_audio_pause(true);
            ki_desktop_fmv_stop_sound();
            stepFmv(direction);
            ki_fmv_arm_repeat(&fmvTransport, direction);
        }
        return;
    }
    if (command == KI_MENU_LOOP) {
        return;
    }
    if (fmvMenu.page == FMV_SOUND_TEST && (command == KI_MENU_BACK || command == KI_MENU_SELECT)) {
        if (command == KI_MENU_BACK) {
            leaveSoundTest();
            ki_sound_sets_move(&fmvMenu, &soundSets, FMV_BACK);
        } else {
            ki_desktop_fmv_stop_sound();
            fmvMenu.sound_playing = !fmvMenu.sound_playing;
            if (fmvMenu.sound_playing) {
                playSoundTest();
            }
        }
    } else if (command == KI_MENU_BACK && fmvMenu.page == FMV_EXTRAS) {
        if (extrasFromTitle) {
            closeMenu();
        } else {
            show(Root);
        }
    } else if (command == KI_MENU_SELECT && fmvMenu.page >= FMV_FIGHTER &&
               fmvMenu.page <= FMV_ARCADE) {
        const unsigned clip = ki_fmv_menu_clip(&fmvMenu);
        if (!ki_fmv_fighter_unlocked(&fmvMenu, fmvClears()) ||
            !ki_fmv_has_clip(clip, &fmvMenu, fmvEyedolEnding)) {
            return;
        }
        ki_desktop_fmv_stop_sound();
        fmvTransport = (KiFmvTransport){.loop = fmvTransport.loop};
        fmvClock = 0;
        playingFmv = true;
    } else {
        static const unsigned commands[] = {FMV_UP,    FMV_DOWN,   FMV_LEFT,
                                            FMV_RIGHT, FMV_SELECT, FMV_BACK};
        const unsigned prior_page = fmvMenu.page, prior_row = fmvMenu.row;
        offerSoundSets();
        ki_sound_sets_move(&fmvMenu, &soundSets, commands[command]);
        if (fmvMenu.page == FMV_SOUND_TEST && prior_page != FMV_SOUND_TEST) {
            ki_audio_use_music_pack(false);
            ki_desktop_fmv_stop_sound();
        } else if (fmvMenu.page == FMV_SOUND_TEST && fmvMenu.row != prior_row &&
                   fmvMenu.sound_playing) {
            ki_desktop_fmv_stop_sound();
            fmvMenu.sound_playing = false;
        }
    }
}

static void pick(LocalPicker picker) {
    closeMenu();
    ki_desktop_begin_local_picker(picker);
    ki_desktop_render();
}

void ki_desktop_menu_title_action(KiDesktopTitleAction action) {
    switch (action) {
    case KI_TITLE_PRACTICE:
        pick(LocalPickerPractice);
        break;
    case KI_TITLE_OPTIONS:
        ki_desktop_menu_options();
        break;
    case KI_TITLE_EXTRAS:
        openExtras();
        break;
    case KI_TITLE_HANDLED:
        break;
    }
}

/* The shared names are in the N64 menus' sentence case. */
static void titleCase(char *out, size_t size, const char *text) {
    snprintf(out, size, "%s", text);
    for (char *c = out; *c; ++c) {
        if ((c == out || c[-1] == ' ') && *c >= 'a' && *c <= 'z') {
            *c -= 'a' - 'A';
        }
    }
}

static int compareRowTitles(const void *left, const void *right) {
    const Row *a = left, *b = right;
    return strcmp(a->title, b->title);
}

static unsigned rowsForPage(Row rows[MaxRows]) {
    unsigned count = 0;
#define ROW(title, value, action, argument)                                                        \
    do {                                                                                           \
        assert(count < MaxRows);                                                                   \
        rows[count++] = (Row){title, value, action, argument, NULL};                               \
    } while (0)
    switch (page) {
    case Closed:
    case Extras:
    case ComboWatch:
        break;
    case Root:
        ROW("Resume", NULL, Resume, 0);
        ROW("Mode", NULL, OpenMode, 0);
        if (!ki_desktop.options.sessionEnabled) {
            ROW("Character Select", NULL, SelectFighters,
                ki_desktop.practice.active ? LocalPickerPractice : LocalPickerLab);
        } else if (ki_desktop.session.phase == KI_SESSION_SELECT) {
            ROW("Character Select", NULL, Resume, 0);
        }
        ROW("Stage Select", NULL, OpenStage, 0);
        if (liveBackdrop || ki_desktop.practice.active) {
            ROW("Move List", NULL, OpenMoves, 0);
        }
        if (ki_desktop.practice.active) {
            ROW("Training Settings", NULL, OpenTraining, 0);
            ROW("Reset Practice", NULL, ResetPractice, 0);
            ROW("Combo Challenges", NULL, OpenComboChallenges, 0);
        }
        if (!liveBackdrop) {
            ROW("Extras", NULL, OpenExtras, 0);
        }
        ROW("Options", NULL, OpenOptions, 0);
        if (liveBackdrop) {
            ROW("Quit", NULL, QuitFight, 0);
        }
        break;
    case Picker:
        ROW("Resume Selection", NULL, Resume, 0);
        ROW("Cancel Selection", NULL, CancelPicker, 0);
        break;
    case Mode:
        ROW("Arcade", NULL, SelectArcade, 0);
        ROW("Practice", NULL, SelectPractice, 0);
        break;
    case Options:
        ROW("Configure Controls", NULL, OpenControls, 0);
        ROW("Presentation", NULL, OpenPresentation, 0);
        ROW("Gameplay", NULL, OpenGameplay, 0);
        ROW("Bilinear Filtering", ki_desktop.bilinearFiltering ? "On" : "Off",
            ToggleBilinearFiltering, 0);
        ROW("Toggle Fullscreen", NULL, ToggleFullscreen, 0);
        if (ki_desktop_host_has_logs()) {
            ROW("Open Diagnostic Logs", NULL, OpenLogs, 0);
        }
        break;
    case Gameplay:
        ROW("CPU Difficulty", difficultyNames[ki_desktop.arcadeDifficultySetting], ChangeDifficulty,
            0);
        ROW("AI Combo Breaker Freq", aiBreakerNames[ki_desktop.arcadeBreakerFrequency],
            ChangeAiBreakerFrequency, 0);
        ROW("Combo Breakers", ki_desktop.easyComboBreakers ? "Easy" : "Normal", ChangeComboBreakers,
            0);
        if (ki_desktop_title_active()) {
            ROW("Arcade Bug Fixes", NULL, OpenBugFixes, 0);
        }
        break;
    case BugFixes:
        for (unsigned i = 0; i < KI_BUG_FIX_COUNT; ++i) {
            const uint8_t flag = ki_bug_fix_entries[i].flag;
            ROW(ki_bug_fix_entries[i].label, ki_desktop.bugFixes & flag ? "On" : "Off",
                ToggleBugFix, flag);
            ROW("Details", NULL, OpenBugFixDetails, 0);
        }
        break;
    case Controls:
        ROW("Player", controlsPlayer ? "2" : "1", ChangeControlsPlayer, 0);
        rows[count++] = (Row){"", "Keyboard", ReadOnly, 0, "Controller"};
        for (unsigned a = 0; a < KI_CONTROL_ACTIONS; ++a) {
            bool waiting = captureAction == (int)a;
            unsigned key = ki_desktop.controls.keys[controlsPlayer][a];
            assert(count < MaxRows);
            rows[count++] = (Row){
                ki_control_action_name(a),
                waiting              ? "..."
                : key == KI_KEY_NONE ? "None"
                                     : ki_desktop_host_key_name(key),
                AssignControl,
                (int)a,
                waiting ? "..."
                        : ki_desktop_host_pad_name(controlsPlayer,
                                                   ki_desktop.controls.pad[controlsPlayer][a]),
            };
        }
        ROW("Restore Defaults", NULL, RestoreControls, 0);
        break;
    case Debug:
        ROW("Unlock Fighter FMVs", unlockFighterMovies ? "On" : "Off", ToggleFighterMovies, 0);
        break;
    case Presentation: {
        ROW("Preset", displayChoice(Preset), ChangePresentation, Preset);
        ROW("Music", displayChoice(Music), ChangePresentation, Music);
        ROW("Sound Effects", "Original", ReadOnly, 0);
        ROW("Announcer", displayChoice(Voices), ChangePresentation, Voices);
        ROW("Graphics", displayChoice(Graphics), ChangePresentation, Graphics);
        ROW("Viewport", displayChoice(Viewport), ChangePresentation, Viewport);
        ROW("Stages", displayChoice(Stages), ChangePresentation, Stages);
        ROW("Gameplay", displayChoice(GameplaySetting), ChangePresentation, GameplaySetting);
        if (presentationPreview) {
            ROW("Continue", NULL, ApplyPresentation, 0);
        }
        break;
    }
    case StageGroups:
        if (ki_desktop_stage_available(-1)) {
            ROW("Automatic (Arcade)", NULL, JumpStage, -1);
        }
        ROW("Killer Instinct", NULL, StageGroup, 0);
        ROW("Killer Instinct 2", NULL, StageGroup, 1);
        break;
    case StageList:
        /* The shared menu labels in the N64's alphabetical order. */
        for (unsigned stage = 0; stage < ki_stage_count(); ++stage) {
            if ((stage >= DESKTOP_STAGE_FIRST_KI2) == ki2Stages) {
                ROW(ki_stage_label_at(stage), NULL, JumpStage, (int)stage);
            }
        }
        qsort(rows, count, sizeof *rows, compareRowTitles);
        break;
    case Training:
        ROW("P2 Health", NULL, OpenHealth, 0);
        ROW("Auto Refresh", ki_desktop.practice.auto_refresh ? "On" : "Off", ChangeRefill, 0);
        ROW("Match Clock", ki_practice_clock_name(ki_desktop.practice.match_clock), ChangeClock, 0);
        break;
    case P2Health: {
        static char names[KI_P2_HEALTH_STATES][20], percents[KI_P2_LIFE_BARS][8];
        for (unsigned i = 0; i < KI_P2_HEALTH_STATES; ++i) {
            const bool bar = i < KI_P2_LIFE_BARS;
            titleCase(names[i], sizeof names[i], ki_practice_health_name(i));
            if (bar) {
                snprintf(percents[i], sizeof percents[i], "%u%%", healthPercent[i]);
            }
            ROW(names[i], bar ? percents[i] : NULL, bar ? SetHealthBar : SetHealth, (int)i);
        }
        break;
    }
    case ComboChallenges: {
        for (unsigned i = 0; i < KI_COMBO_FIGHTER_COUNT; ++i) {
            ROW(ki_practice_fighter_name(ki_combo_fighter(i)), NULL, OpenFighterCombos, i);
        }
        /* As on the N64, the list ends with a way straight back into the fight. */
        ROW("Back to Practice", NULL, Resume, 0);
        break;
    }
    case FighterCombos: {
        static char values[KI_COMBO_CHALLENGE_COUNT][24];
        const unsigned options = ki_combo_challenge_count(comboFighterRow);
        for (unsigned i = 0; i < options; ++i) {
            const unsigned index = ki_combo_challenge_index(comboFighterRow, i);
            const KiComboChallenge *challenge = &ki_combo_challenges[index];
            snprintf(values[i], sizeof values[i], "%u hits%s", challenge->hits,
                     ki_desktop_combo_completed(challenge) ? "  Done" : "");
            ROW(ki_combo_kind_name(challenge->kind), values[i], WatchCombo, index);
        }
        break;
    }
    case Moves: {
        const KiPracticeMovePage moves = ki_practice_move_page(moveFighter, movePage);
        for (unsigned i = 0; i < moves.count; ++i) {
            const KiPracticeMove *move = ki_practice_move(moveFighter, moves.first + i);
            ROW(move->name, move->input, ReadOnly, 0);
        }
        break;
    }
    }
#undef ROW
    return count;
}

static unsigned rowHeight(void) {
    return page == Moves ? 26 : 14;
}

static unsigned visibleRows(unsigned count) {
    unsigned visible = 171 / rowHeight();
    /* The move list keeps one size as its pages change. */
    return count < visible && page != Moves ? count : visible;
}

static bool adjusts(Action action) {
    return action == ChangePresentation || action == ChangeDifficulty || action == SetHealthBar ||
           action == ChangeRefill || action == ChangeClock || action == ChangeComboBreakers ||
           action == ChangeAiBreakerFrequency || action == ToggleBilinearFiltering ||
           action == ToggleBugFix || action == ChangeControlsPlayer;
}

/* Back closes the menu or returns to the page above. */
static void menuBack(void) {
    switch (page) {
    case Presentation:
        finishPresentation();
        if (presentationPreview) {
            closeMenu();
        }
        break;
    case Options:
        if (ki_desktop_title_active()) {
            closeMenu();
        } else {
            show(Root);
        }
        break;
    case Gameplay:
        show(Options);
        cursor = gameplayOptionsRow;
        break;
    case BugFixes:
        show(Gameplay);
        cursor = bugFixesGameplayRow;
        break;
    case Root:
    case Picker:
    case Debug:
        closeMenu();
        break;
    case StageList:
        show(StageGroups);
        break;
    case FighterCombos: {
        show(ComboChallenges);
        cursor = comboFighterRow;
        const unsigned visible = visibleRows(KI_COMBO_FIGHTER_COUNT);
        first = cursor < visible ? 0 : cursor - visible + 1;
        break;
    }
    case Controls:
        show(Options);
        break;
    case P2Health:
        show(Training);
        break;
    default:
        show(Root);
        break;
    }
}

/* Up and Down move the cursor and keep it in the visible rows. */
static void menuMove(KiMenuCommand command, unsigned count) {
    cursor = (cursor + (command == KI_MENU_UP ? count - 1 : 1)) % count;
    unsigned visible = visibleRows(count);
    if (cursor < first) {
        first = cursor;
    }
    if (cursor >= first + visible) {
        first = cursor - visible + 1;
    }
}

/* Rows that change a setting in place. */
static void changeSetting(Row row, int direction) {
    switch (row.action) {
    case ToggleFighterMovies:
        unlockFighterMovies = !unlockFighterMovies;
        break;
    case ChangeRefill:
        ki_desktop.practice.auto_refresh = !ki_desktop.practice.auto_refresh;
        break;
    case ChangeClock:
        ki_desktop.practice.match_clock =
            (ki_desktop.practice.match_clock + KI_PRACTICE_CLOCK_MODES + direction) %
            KI_PRACTICE_CLOCK_MODES;
        ki_practice_reset_clock(&ki_desktop.practice, &ki_desktop.game);
        ki_desktop_render();
        break;
    case ChangeDifficulty:
        ki_desktop.arcadeDifficultySetting =
            (ki_desktop.arcadeDifficultySetting + KI_ARCADE_DIFFICULTY_COUNT + direction) %
            KI_ARCADE_DIFFICULTY_COUNT;
        break;
    case ChangeAiBreakerFrequency:
        ki_desktop.arcadeBreakerFrequency =
            (ki_desktop.arcadeBreakerFrequency + KI_CPU_BREAKERS_COUNT + direction) %
            KI_CPU_BREAKERS_COUNT;
        if (liveBackdrop) {
            KiCombatRuntime *combat = &ki_desktop.game.combat;
            combat->cpu_breaker_frequency = ki_desktop.arcadeBreakerFrequency;
            memset(combat->cpu_breaker_delay, 0, sizeof combat->cpu_breaker_delay);
        }
        break;
    case ChangeComboBreakers:
        ki_desktop.easyComboBreakers = !ki_desktop.easyComboBreakers;
        ki_desktop.game.combat.easy_combo_breakers = ki_desktop.easyComboBreakers;
        break;
    case ToggleBugFix:
        ki_desktop_toggle_bug_fix(row.argument);
        break;
    case ToggleBilinearFiltering:
        ki_desktop.bilinearFiltering = !ki_desktop.bilinearFiltering;
        break;
    case ChangeControlsPlayer:
        controlsPlayer ^= 1;
        break;
    case ChangePresentation:
        changePresentation((unsigned)row.argument, direction);
        applyPresentation();
        break;
    default:
        break;
    }
}

/* Rows that open a page or start something. */
static void runAction(Row row, int direction) {
    switch (row.action) {
    case ReadOnly:
        break;
    case Resume:
        closeMenu();
        break;
    case OpenMode:
        show(Mode);
        break;
    case OpenStage:
        show(StageGroups);
        break;
    case OpenOptions:
        show(Options);
        break;
    case OpenGameplay:
        gameplayOptionsRow = cursor;
        show(Gameplay);
        break;
    case OpenBugFixes:
        bugFixesGameplayRow = cursor;
        show(BugFixes);
        break;
    case OpenBugFixDetails:
        bugFixDetailsOpen = true;
        break;
    case OpenControls:
        show(Controls);
        controlsPlayer = 0;
        break;
    case AssignControl:
        captureAction = row.argument;
        break;
    case RestoreControls:
        ki_desktop_restore_controls(controlsPlayer);
        break;
    case OpenExtras:
        openExtras();
        break;
    case SelectFighters:
        pick(row.argument);
        break;
    case CancelPicker:
        ki_desktop_finish_local_picker(false);
        closeMenu();
        ki_desktop_render();
        break;
    case ToggleFullscreen:
        closeMenu();
        ki_desktop_host_toggle_fullscreen();
        break;
    case OpenLogs:
        ki_desktop_host_open_logs();
        break;
    case SelectArcade:
    case QuitFight:
        ki_desktop_select_arcade(liveBackdrop);
        closeMenu();
        break;
    case SelectPractice:
        pick(LocalPickerPractice);
        break;
    case StageGroup:
        ki2Stages = row.argument;
        show(StageList);
        break;
    case JumpStage:
        ki_desktop_jump_stage(row.argument);
        closeMenu();
        break;
    case OpenComboChallenges:
        slowdownEnd = 0;
        show(ComboChallenges);
        break;
    case OpenFighterCombos:
        comboFighterRow = row.argument;
        show(FighterCombos);
        break;
    case WatchCombo:
        if (ki_desktop_combo_watch(row.argument)) {
            comboRow = cursor;
            comboClock = 0;
            comboTransport = (KiFmvTransport){0};
            show(ComboWatch);
        }
        break;
    case OpenTraining:
        show(Training);
        break;
    case OpenHealth:
        show(P2Health);
        break;
    case OpenMoves:
        show(Moves);
        movePage = 0;
        break;
    case ResetPractice:
        ki_desktop.paused = false;
        ki_desktop_reset_from_input();
        closeMenu();
        ki_desktop_render();
        break;
    case OpenPresentation:
        beginPresentation(false);
        break;
    case ApplyPresentation:
        finishPresentation();
        if (presentationPreview) {
            closeMenu();
        }
        break;
    default:
        changeSetting(row, direction);
        break;
    }
}

/* Leaving a challenge opens the full Combo Challenges list, on the fighter
 * just played, with Back to Practice at its end. */
static void returnToComboCatalog(void) {
    ki_desktop_combo_back();
    beginMenu(ComboChallenges, false, 0);
    cursor = comboFighterRow;
}

static void comboCommand(KiMenuCommand command) {
    switch (command) {
    case KI_MENU_BACK:
        returnToComboCatalog();
        break;
    case KI_MENU_SELECT:
        ki_desktop_combo_restart(false);
        closeMenu();
        break;
    case KI_MENU_UP:
        comboTransport.paused = !comboTransport.paused;
        comboClock = 0;
        break;
    case KI_MENU_DOWN:
        ki_desktop_combo_restart(true);
        comboClock = 0;
        break;
    case KI_MENU_LEFT:
    case KI_MENU_RIGHT:
        if (comboTransport.paused || ki_desktop_combo_replay()->failed) {
            comboTransport.paused = true;
            ki_fmv_arm_repeat(&comboTransport,
                              command == KI_MENU_RIGHT ? KI_FMV_HOLD_RIGHT : KI_FMV_HOLD_LEFT);
            ki_desktop_combo_seek(command == KI_MENU_RIGHT ? 1 : -1);
        }
        break;
    default:
        break;
    }
}

bool ki_desktop_menu_capturing(void) {
    return page == Controls && captureAction != NoCapture;
}

void ki_desktop_menu_capture_key(unsigned key) {
    if (ki_desktop_menu_capturing()) {
        ki_controls_assign_key(&ki_desktop.controls, controlsPlayer, (unsigned)captureAction, key);
        captureAction = NoCapture;
        ki_desktop_save_controls();
    }
}

void ki_desktop_menu_capture_pad(unsigned input) {
    if (ki_desktop_menu_capturing() && input < KI_PAD_INPUTS) {
        ki_controls_assign_pad(&ki_desktop.controls, controlsPlayer, (unsigned)captureAction,
                               input);
        captureAction = NoCapture;
        ki_desktop_save_controls();
    }
}

void ki_desktop_menu_capture_cancel(void) {
    captureAction = NoCapture;
}

unsigned ki_desktop_menu_repeat(unsigned player, unsigned held, unsigned pressed) {
    enum { RepeatDelay = 400000, RepeatInterval = 80000 }; /* Microseconds. */

    static struct {
        unsigned direction;
        uint64_t due;
    } repeat[2];

    const unsigned vertical = 1u << KI_MENU_UP | 1u << KI_MENU_DOWN;
    const uint64_t now = ki_ticks();
    held &= vertical;
    if (!ki_desktop_menu_active() || ki_desktop_fmv_playing() || ki_desktop_combo_watching() ||
        (held != 1u << KI_MENU_UP && held != 1u << KI_MENU_DOWN)) {
        repeat[player].direction = 0;
    } else if (pressed & held) {
        repeat[player].direction = held;
        repeat[player].due = now + RepeatDelay;
    } else if (repeat[player].direction == held && now >= repeat[player].due) {
        repeat[player].due = now + RepeatInterval;
        return held;
    }
    return 0;
}

void ki_desktop_menu_command(KiMenuCommand command) {
    if (ki_desktop_menu_capturing()) {
        return;
    }
    /* Only the move list has pages. */
    if ((command == KI_MENU_PREVIOUS_PAGE || command == KI_MENU_NEXT_PAGE) && page != Moves) {
        return;
    }
    if (bugFixDetailsOpen && page == BugFixes) {
        if (command == KI_MENU_BACK || command == KI_MENU_SELECT || command == KI_MENU_DETAILS) {
            bugFixDetailsOpen = false;
        }
        return;
    }
    if (command == KI_MENU_DETAILS) {
        bugFixDetailsOpen = page == BugFixes;
        return;
    }
    if (page == ComboWatch) {
        comboCommand(command);
        return;
    }
    if (page == Closed) {
        return;
    }
    if (page == Extras) {
        extrasCommand(command);
        return;
    }
    if (command == KI_MENU_LOOP) {
        return;
    }
    if (command == KI_MENU_BACK) {
        menuBack();
        return;
    }
    Row rows[MaxRows];
    unsigned count = rowsForPage(rows);
    if (!count) {
        return;
    }
    if (page == Moves) {
        /* Left and Right turn the page; Up and Down scroll it. */
        const unsigned pages = ki_practice_move_page(moveFighter, 0).pages;
        const unsigned visible = visibleRows(count);
        const bool back = command == KI_MENU_LEFT || command == KI_MENU_PREVIOUS_PAGE;
        const bool next = command == KI_MENU_RIGHT || command == KI_MENU_NEXT_PAGE;
        if ((back || next) && pages > 1) {
            movePage = (movePage + (back ? pages - 1 : 1)) % pages;
            cursor = first = 0;
        } else if (command == KI_MENU_UP && first > 0) {
            cursor = --first;
        } else if (command == KI_MENU_DOWN && first + visible < count) {
            cursor = ++first;
        }
        return;
    }
    if (command == KI_MENU_UP || command == KI_MENU_DOWN) {
        menuMove(command, count);
        return;
    }
    Row row = rows[cursor];
    int direction = command == KI_MENU_LEFT ? -1 : 1;
    if (row.action == SetHealth || row.action == SetHealthBar) {
        if (command == KI_MENU_SELECT) {
            ki_desktop_set_practice_health(row.argument, healthPercent);
            closeMenu();
            ki_desktop_render();
        } else if (row.action == SetHealthBar) {
            healthPercent[row.argument] =
                ki_practice_health_step(healthPercent[row.argument], direction);
        }
        return;
    }
    if (command != KI_MENU_SELECT && !adjusts(row.action)) {
        return;
    }
    runAction(row, direction);
}

static void text(uint16_t *ink, const char *value, int x, int y, unsigned rgb, unsigned font) {
    char label[44];
    snprintf(label, sizeof label, "%s", value);
    for (char *c = label; *c; ++c) {
        if (*c >= 'a' && *c <= 'z') {
            *c -= 'a' - 'A';
        }
    }
    ki_selection_text_left_ink(&ki_desktop.selection, ink, label, x, y, font, 0,
                               ki_desktop_menu_ink(rgb));
}

static unsigned panelTop(unsigned visible) {
    return (240 - (Header + visible * rowHeight() + Footer)) / 2;
}

static unsigned menuWidth(void) {
    return ki_desktop.imageHeight * 4 / 3;
}

static unsigned menuMargin(void) {
    return (ki_desktop.imageWidth - menuWidth()) / 2;
}

static int menuLeft(void) {
    if (page == Options || page == Gameplay || page == Controls) {
        return 8;
    }
    return page == StageList && ki_desktop.practice.active ? 10 : MenuLeft;
}

static int menuRight(void) {
    return 320 - menuLeft();
}

/* Where each visible row's "<" arrow ended when last drawn, in menu units, or
 * -1 for a row without one. Clicks on it step the value back. */
static float leftArrows[MaxRows];

enum {
    BugDetailsLeft = 13,
    BugDetailsRight = 307,
    BugDetailsTop = 75,
    BugDetailsBottom = 193,
    BugDetailsClose = 173
};

void ki_desktop_menu_click(double x, double y) {
    if (playingFmv || page == ComboWatch || ki_desktop_menu_capturing()) {
        return;
    }
    x = (x - menuMargin()) * 320 / menuWidth();
    y = y * 240 / ki_desktop.imageHeight;
    if (page == BugFixes && bugFixDetailsOpen) {
        if (x >= BugDetailsLeft && x < BugDetailsRight && y >= BugDetailsClose &&
            y < BugDetailsBottom) {
            ki_desktop_menu_command(KI_MENU_BACK);
        }
        return;
    }
    if (page == Closed) {
        if (ki_desktop_title_active()) {
            ki_desktop_menu_title_action(ki_desktop_title_click(x, y));
        }
        return;
    }

    if (page == Extras) {
        const unsigned count = ki_sound_sets_rows(&fmvMenu, &soundSets);
        if (fmvMenu.page == FMV_SOUND_TEST && y >= 101 && y < 127) {
            ki_desktop_menu_command(x < 62    ? KI_MENU_LEFT
                                    : x > 258 ? KI_MENU_RIGHT
                                              : KI_MENU_SELECT);
        } else if (fmvMenu.page == FMV_SOUND_TEST && y >= 196 && y < 219 && x < 160) {
            ki_desktop_menu_command(KI_MENU_SELECT);
        } else if (x >= 65 && x < 255 && y >= 98 && y < 98 + count * 19) {
            fmvMenu.row = (unsigned)(y - 98) / 19;
            ki_desktop_menu_command(KI_MENU_SELECT);
        } else if (y >= 196 && y < 219) {
            ki_desktop_menu_command(KI_MENU_BACK);
        } else if (fmvMenu.page == FMV_FIGHTER && y >= 62 && y < 93) {
            ki_desktop_menu_command(x < 160 ? KI_MENU_LEFT : KI_MENU_RIGHT);
        }
        return;
    }

    Row rows[MaxRows];
    const unsigned count = rowsForPage(rows);
    unsigned visible = visibleRows(count);
    unsigned top = panelTop(visible) + Header - 3;
    unsigned bottom = top + visible * rowHeight();
    if (x < menuLeft() || x >= menuRight() || y < top || y >= bottom + Footer) {
        return;
    }
    if (y >= bottom) {
        ki_desktop_menu_command(page == BugFixes && x < 160 ? KI_MENU_SELECT : KI_MENU_BACK);
    } else if (page != Moves && first + (unsigned)(y - top) / rowHeight() < count) {
        cursor = first + (unsigned)(y - top) / rowHeight();
        const float arrow = leftArrows[cursor - first];
        const bool arrows = adjusts(rows[cursor].action) && arrow >= 0;
        ki_desktop_menu_command(arrows && x >= arrow - 7 && x < arrow + 5 ? KI_MENU_LEFT
                                : arrows && x >= menuRight() - 21         ? KI_MENU_RIGHT
                                                                          : KI_MENU_SELECT);
    }
}

static void compose(uint8_t *output, const uint16_t *ink, int left, int top, int right, int bottom,
                    unsigned background, bool translucent) {
    unsigned width = menuWidth(), margin = menuMargin();
    unsigned imageHeight = ki_desktop.imageHeight, stride = ki_desktop.imageWidth;
    for (unsigned y = top * imageHeight / 240; y < (unsigned)bottom * imageHeight / 240; ++y) {
        for (unsigned x = left * width / 320; x < (unsigned)right * width / 320; ++x) {
            unsigned color = ink[(y * 240 / imageHeight) * 320 + x * 320 / width];
            if (!color && background == 0 && translucent) {
                continue;
            }
            uint8_t *pixel = output + (y * stride + margin + x) * 4;
            for (unsigned channel = 0; channel < 3; ++channel) {
                unsigned base = (background >> (16 - channel * 8)) & 255;
                pixel[channel] = color         ? ((color >> (channel * 5)) & 31) * 255 / 31
                                 : translucent ? (base * 5 + pixel[channel]) / 6
                                               : base;
            }
        }
    }
}

/* Menu text sizes: cap heights in menu units. */
static const float TitleSize = 9, RowSize = 6.5f, DetailSize = 5.5f;
/* The space between a value and its arrows, in menu units. */
static const float ArrowGap = 5;

/* Footer hints: a key cap, then what the key does. */
typedef enum { KeyText, KeyLeftRight, KeyUpDown } HintKey;

typedef struct {
    HintKey kind;
    const char *key, *action;
} Hint;

static const float HintGap = 12, CapPad = 2.5f;

/* Draws a key cap from x whose text has its top at y. Returns its right edge. */
static float drawKeyCap(KiCanvas *c, float x, float y, const char *key, float width) {
    if (key) {
        width = ki_canvas_text_width(c, key, DetailSize) + 2 * CapPad;
    }
    ki_canvas_fill(c, x, y - CapPad, width, DetailSize + 2 * CapPad, KI_MENU_EDGE, 255);
    if (key) {
        ki_canvas_text(c, key, x + CapPad, y, DetailSize, KI_MENU_TEXT, KI_ALIGN_LEFT);
    }
    return x + width;
}

/* Draws a key cap holding an arrow that points along (dx, dy). */
static float drawArrowCap(KiCanvas *c, float x, float y, int dx, int dy) {
    const float size = DetailSize + 2 * CapPad;
    const float right = drawKeyCap(c, x, y, NULL, size);
    const float cx = x + size / 2, cy = y + DetailSize / 2, r = DetailSize * 0.45f;
    const float px[3] = {cx + dx * r, cx - dx * r * 0.6f - dy * r, cx - dx * r * 0.6f + dy * r};
    const float py[3] = {cy + dy * r, cy - dy * r * 0.6f + dx * r, cy - dy * r * 0.6f - dx * r};
    ki_canvas_triangle(c, px, py, KI_MENU_TEXT);
    return right;
}

static float drawHint(KiCanvas *c, float x, float y, Hint hint) {
    if (hint.kind == KeyText) {
        x = drawKeyCap(c, x, y, hint.key, 0);
    } else {
        const bool across = hint.kind == KeyLeftRight;
        x = drawArrowCap(c, x, y, across ? -1 : 0, across ? 0 : -1) + 1;
        x = drawArrowCap(c, x, y, across ? 1 : 0, across ? 0 : 1);
    }
    return x + 3 +
           ki_canvas_text(c, hint.action, x + 3, y, DetailSize, KI_MENU_MUTED, KI_ALIGN_LEFT);
}

/* Rows that open another page carry a mark at the right edge. */
static bool opensPage(Action action) {
    return action == OpenMode || action == OpenStage || action == OpenOptions ||
           action == OpenGameplay || action == OpenBugFixes || action == OpenControls ||
           action == OpenPresentation || action == OpenExtras || action == StageGroup ||
           action == OpenTraining || action == OpenHealth || action == OpenMoves ||
           action == OpenComboChallenges || action == OpenFighterCombos;
}

static void upper(char *out, size_t size, const char *text) {
    snprintf(out, size, "%s", text);
    for (char *c = out; *c; ++c) {
        if (*c >= 'a' && *c <= 'z') {
            *c -= 'a' - 'A';
        }
    }
}

/* The open menu at the window's resolution, over the game image. */
static void drawMenu(KiCanvas *c) {
    static const char *const titles[] = {
        [Root] = "Game Menu",
        [Picker] = "Character Select",
        [Options] = "Options",
        [Gameplay] = "Gameplay",
        [BugFixes] = "Arcade Bug Fixes",
        [Controls] = "Configure Controls",
        [Presentation] = "Presentation",
        [Mode] = "Mode",
        [StageGroups] = "Stage Select",
        [Training] = "Training Settings",
        [P2Health] = "P2 Health",
        [ComboChallenges] = "Combo Challenges",
        [Debug] = "Debug",
    };
    Row rows[MaxRows];
    unsigned count = rowsForPage(rows), visible = visibleRows(count);
    float top = panelTop(visible), bottom = 239 - top;
    float left = menuLeft(), right = menuRight(), rowH = rowHeight();
    /* Every row's closing arrow or submenu mark ends at the same edge. */
    const float markRight = right - 12;
    const float arrowWidth = ki_canvas_text_width(c, ">", RowSize);
    char label[64];
    /* Over a live fight the panel lets a sixth of the frame show through. */
    ki_canvas_fill(c, left, top, right - left, bottom - top, KI_MENU_PANEL,
                   liveBackdrop ? 213 : 255);
    ki_canvas_fill(c, left, top, 0.5f, bottom - top, KI_MENU_EDGE, 255);
    ki_canvas_fill(c, right - 0.5f, top, 0.5f, bottom - top, KI_MENU_EDGE, 255);
    ki_canvas_fill(c, left, bottom - 0.5f, right - left, 0.5f, KI_MENU_EDGE, 255);
    ki_canvas_fill(c, left, top, right - left, 2, KI_MENU_ACCENT, 255);
    const char *title = page == StageList ? (ki2Stages ? "Killer Instinct 2" : "Killer Instinct")
                        : page == FighterCombos
                            ? ki_practice_fighter_name(ki_combo_fighter(comboFighterRow))
                        : page == Moves                ? ki_practice_fighter_name(moveFighter)
                        : page == Root && liveBackdrop ? "Paused"
                                                       : titles[page];
    upper(label, sizeof label, title);
    const float titleWidth =
        ki_canvas_text(c, label, left + 12, top + 10, TitleSize, KI_MENU_TITLE, KI_ALIGN_LEFT);
    const KiPracticeMovePage moves =
        page == Moves ? ki_practice_move_page(moveFighter, movePage) : (KiPracticeMovePage){0};
    if (moves.count) {
        /* Fighter, then the section and its page: TJ COMBO  SPECIAL MOVES  1/4. */
        char counter[16];
        snprintf(counter, sizeof counter, "%u/%u", movePage + 1, moves.pages);
        upper(label, sizeof label, ki_practice_move_section_name(moves.section));
        ki_canvas_text(c, label, left + 12 + titleWidth + 8, top + 10, TitleSize, KI_MENU_TEXT,
                       KI_ALIGN_LEFT);
        ki_canvas_text(c, counter, right - 12, top + 10, TitleSize, KI_MENU_MUTED, KI_ALIGN_RIGHT);
    }

    for (unsigned offset = 0; offset < visible && first + offset < count; ++offset) {
        unsigned i = first + offset;
        Row row = rows[i];
        float boxTop = top + Header - 3 + offset * rowH, boxHeight = rowH - 2;
        float textTop = boxTop + (boxHeight - RowSize) / 2;
        if (i == cursor && page != Moves) {
            /* A scrolling page keeps a gap between the highlight and its scrollbar. */
            const float highlightWidth = right - left - (count > visible ? 16 : 12);
            ki_canvas_fill(c, left + 6, boxTop, highlightWidth, boxHeight, KI_MENU_HIGHLIGHT, 255);
            ki_canvas_fill(c, left + 6, boxTop, 1.5f, boxHeight, KI_MENU_ACCENT, 255);
        }
        bool header = row.action == ReadOnly && !*row.title;
        if (page == Moves) {
            textTop = boxTop + 4;
        }
        const float indent = row.action == OpenBugFixDetails ? 16 : 0;
        ki_canvas_text(c, row.title, left + 12 + indent, textTop, RowSize,
                       row.action == ApplyPresentation ? KI_MENU_TITLE : KI_MENU_TEXT,
                       KI_ALIGN_LEFT);
        unsigned valueInk = header ? KI_MENU_ACCENT : KI_MENU_MUTED;
        leftArrows[offset] = -1;
        if (row.value && page == Moves) {
            ki_canvas_text(c, row.value, left + 12, textTop + RowSize + 5, DetailSize,
                           KI_MENU_MUTED, KI_ALIGN_LEFT);
        } else if (row.value && page == Controls && row.action != ChangeControlsPlayer) {
            /* The controls table keeps its keyboard and controller columns. */
            ki_canvas_text(c, row.value, KeyColumn, textTop, RowSize, valueInk, KI_ALIGN_LEFT);
        } else if (row.value) {
            /* Option values end at one edge: "< Value >" with its arrow on the edge, and a
             * value without arrows lined up with the arrowed values. */
            const bool arrows = adjusts(row.action) && row.action != ToggleBugFix;
            const float valueRight = markRight - arrowWidth - ArrowGap;
            const float valueWidth = ki_canvas_text(c, row.value, valueRight, textTop, RowSize,
                                                    valueInk, KI_ALIGN_RIGHT);
            if (arrows) {
                leftArrows[offset] = valueRight - valueWidth - ArrowGap;
                ki_canvas_text(c, "<", leftArrows[offset], textTop, RowSize, KI_MENU_ACCENT,
                               KI_ALIGN_RIGHT);
                ki_canvas_text(c, ">", markRight, textTop, RowSize, KI_MENU_ACCENT, KI_ALIGN_RIGHT);
            }
        }
        if (row.value2) {
            ki_canvas_text(c, row.value2, PadColumn, textTop, RowSize, valueInk, KI_ALIGN_LEFT);
        }
        if (opensPage(row.action)) {
            ki_canvas_text(c, ">", markRight, textTop, RowSize, KI_MENU_MUTED, KI_ALIGN_RIGHT);
        }
    }
    if (count > visible) {
        float track = visible * rowH - 1;
        ki_canvas_fill(c, right - 4, top + Header - 3 + track * first / count, 1,
                       track * visible / count, KI_MENU_ACCENT, 255);
    }
    ki_canvas_fill(c, left + 12, bottom - 24, right - left - 24, 0.5f, KI_MENU_EDGE, 255);
    const Action selected = rows[cursor].action;
    const bool capturing = ki_desktop_menu_capturing();
    Hint hints[3];
    unsigned hintCount = 0;
    if (capturing) {
        hints[hintCount++] = (Hint){KeyText, "Esc", "Cancel"};
    } else if (page == Moves) {
        hints[hintCount++] = (Hint){KeyLeftRight, NULL, "Page"};
        hints[hintCount++] = (Hint){KeyUpDown, NULL, "Scroll"};
    } else if (adjusts(selected) && selected != ToggleBugFix) {
        hints[hintCount++] = (Hint){KeyLeftRight, NULL, "Change"};
        if (selected == SetHealthBar) {
            hints[hintCount++] = (Hint){KeyText, "Enter", "Select"};
        }
    } else {
        const char *action = selected == ToggleBugFix    ? "Toggle"
                             : selected == AssignControl ? "Assign"
                             : page == FighterCombos     ? "Watch"
                                                         : "Select";
        hints[hintCount++] = (Hint){KeyText, "Enter", action};
    }
    if (!capturing) {
        hints[hintCount++] = (Hint){KeyText, "Esc", "Back"};
    }
    float hintX = left + 12;
    for (unsigned i = 0; i < hintCount; ++i) {
        hintX = drawHint(c, hintX, bottom - 16, hints[i]) + HintGap;
    }
    /* A note about the row goes at the other end. */
    const char *note = capturing                      ? "Press a key or button"
                       : selected == ChangeDifficulty ? "Applies from the next arcade bout"
                                                      : NULL;
    if (note) {
        ki_canvas_text(c, note, right - 12, bottom - 16, DetailSize,
                       capturing ? KI_MENU_ACCENT : KI_MENU_MUTED, KI_ALIGN_RIGHT);
    }
    if (page == BugFixes && bugFixDetailsOpen) {
        const unsigned fix = cursor / 2;
        const float width = BugDetailsRight - BugDetailsLeft;
        const float height = BugDetailsBottom - BugDetailsTop;
        ki_canvas_fill(c, BugDetailsLeft, BugDetailsTop, width, height, KI_MENU_PANEL, 255);
        ki_canvas_fill(c, BugDetailsLeft, BugDetailsTop, 0.5f, height, KI_MENU_EDGE, 255);
        ki_canvas_fill(c, BugDetailsRight - 0.5f, BugDetailsTop, 0.5f, height, KI_MENU_EDGE, 255);
        ki_canvas_fill(c, BugDetailsLeft, BugDetailsBottom - 0.5f, width, 0.5f, KI_MENU_EDGE, 255);
        ki_canvas_fill(c, BugDetailsLeft, BugDetailsTop, width, 1, KI_MENU_ACCENT, 255);
        ki_canvas_text(c, ki_bug_fix_entries[fix].label, BugDetailsLeft + 11, 82, RowSize,
                       KI_MENU_TITLE, KI_ALIGN_LEFT);
        for (unsigned i = 0; i < KI_BUG_FIX_DETAIL_LINES && ki_bug_fix_entries[fix].details[i];
             ++i) {
            ki_canvas_text(c, ki_bug_fix_entries[fix].details[i], BugDetailsLeft + 11, 101 + 13 * i,
                           RowSize, KI_MENU_TEXT, KI_ALIGN_LEFT);
        }
        ki_canvas_text(c, "Close", BugDetailsLeft + 11, BugDetailsClose + 3, DetailSize,
                       KI_MENU_MUTED, KI_ALIGN_LEFT);
    }
}

/* Loads the menu font once. Returns false, after one log line, when the
 * Resources folder predates it or the file is not a usable font. */
static bool loadMenuFont(void) {
    static const char path[] = "/fonts/BarlowSemiCondensed-SemiBold.ttf";

    static enum { Untried, Loaded, Missing } state;

    if (state == Untried) {
        state = Missing;
        if (ki_asset_exists(path)) {
            int size;
            void *font = ki_asset_load(path, &size);
            state = ki_canvas_font(font, (size_t)size) ? Loaded : Missing;
            free(font);
        }
        if (state == Missing) {
            fprintf(stderr, "MENU_FONT missing or unreadable: assets%s; rebuild the resources\n",
                    path);
        }
    }
    return state == Loaded;
}

bool ki_desktop_menu_overlay(uint8_t *rgba, unsigned width, unsigned height) {
    if (!ki_desktop_menu_active() || page == Extras || page == ComboWatch ||
        ki_desktop_combo_replay()) {
        return false;
    }
    if (!loadMenuFont()) {
        return false;
    }
    KiCanvas canvas;
    ki_canvas_begin(&canvas, rgba, width, height);
    drawMenu(&canvas);
    return true;
}

static bool drawStatus(uint8_t *output) {
    const char *title = NULL, *detail = NULL;
    char label[40];
    if (ki_desktop.localPicker) {
        return false;
    }
    if ((ki_desktop_cpu_driven() || ki_desktop_cabinet_demo()) &&
        ki_desktop_current_cpu()->stopped) {
        title = "CPU INPUT UNSUPPORTED";
        detail = "START OR ENTER TO RESTART";
    } else if (ki_desktop.paused) {
        title = "PAUSED";
        detail = "SPACE TO RESUME";
    } else if (ki_desktop.options.sessionEnabled && !ki_desktop.session.cabinet) {
        switch (ki_desktop.session.phase) {
        case KI_SESSION_RESULT:
            if ((ki_desktop.session.mode == KI_SESSION_ARCADE && ki_desktop.session.winner == 0) ||
                (ki_desktop.session.mode == KI_SESSION_VERSUS && ki_desktop.session.winner != 2) ||
                ki_desktop.game.combat.result_mode != KI_RESULT_ORDINARY) {
                break;
            }
            title = "DRAW";
            if (ki_desktop.session.winner < 2) {
                snprintf(label, sizeof label, "%s WINS",
                         ki_desktop_character_names[ki_desktop.session
                                                        .characters[ki_desktop.session.winner]]);
                for (char *c = label; *c; ++c) {
                    if (*c >= 'a' && *c <= 'z') {
                        *c -= 'a' - 'A';
                    }
                }
                title = label;
            }
            detail = "ENTER OR PUNCH TO CONTINUE";
            break;
        case KI_SESSION_CONTINUE:
            snprintf(label, sizeof label, "CONTINUE? %u",
                     10 - ki_desktop.session.phase_ticks / KI_SESSION_SECOND);
            title = label;
            detail = "ENTER OR PUNCH TO RETRY";
            break;
        case KI_SESSION_GAME_OVER:
            title = "GAME OVER";
            detail = "ENTER OR PUNCH FOR TITLE";
            break;
        default:
            break;
        }
    }
    if (!title) {
        return false;
    }
    memcpy(output, ki_desktop.rgba, ki_desktop.imageWidth * ki_desktop.imageHeight * 4);
    unsigned top = 87;
    unsigned bottom = top + (detail ? 61 : 25);
    uint16_t ink[320 * 240] = {0};
    ki_selection_text(&ki_desktop.selection, ink, title, 160, top + 8, 2, 0);
    if (detail) {
        ki_selection_text(&ki_desktop.selection, ink, detail, 160, top + 34, 2, 0);
    }
    compose(output, ink, 16, top, 304, bottom, KI_MENU_PANEL, true);
    return true;
}

static void drawFmv(uint8_t *output) {
    static uint16_t canvas[320 * 240];
    static unsigned lastClip = EXTRA_CLIPS, lastCharacter, lastTick;
    if (playingFmv) {
        const unsigned clip = ki_fmv_menu_clip(&fmvMenu);
        const unsigned tick = ki_fmv_tick(&fmvTransport);
        if (clip != lastClip || fmvMenu.character != lastCharacter || tick != lastTick) {
            if (!ki_desktop_fmv_draw(clip, fmvMenu.character, tick, canvas)) {
                memset(canvas, 0, sizeof canvas);
                ki_selection_text(&ki_desktop.selection, canvas, "MOVIE UNAVAILABLE", 160, 110, 2,
                                  0);
            }
            lastClip = clip;
            lastCharacter = fmvMenu.character;
            lastTick = tick;
        }
        for (unsigned i = 0; i < ki_desktop.imageWidth * ki_desktop.imageHeight * 4; i += 4) {
            output[i] = output[i + 1] = output[i + 2] = 0;
            output[i + 3] = 255;
        }
    } else {
        lastClip = EXTRA_CLIPS;
        if (!ki_sound_sets_draw(&fmvMenu, &soundSets, &ki_desktop.selection, canvas)) {
            ki_fmv_draw_menu(&fmvMenu, (1u << EXTRA_CLIPS) - 1, fmvEyedolEnding, fmvClears(),
                             &ki_desktop.selection, canvas);
        }
        memcpy(output, ki_desktop.rgba, ki_desktop.imageWidth * ki_desktop.imageHeight * 4);
    }
    compose(output, canvas, 0, 0, 320, 240, 0, false);
}

static void drawComboInputs(uint16_t *ink, const uint16_t *inputs, unsigned count, unsigned y,
                            unsigned highlighted) {
    unsigned x = 14;
    for (unsigned i = 0; i < count; ++i) {
        char label[24];
        ki_combo_input_label(inputs[i], label);
        const unsigned width = strlen(label) * 7 + 12;
        if (x + width > 316) {
            break;
        }
        text(ink, label, x, y, i == highlighted ? KI_MENU_ACCENT : KI_MENU_TEXT, 2);
        x += width;
    }
}

static void drawComboOverlay(uint8_t *output, const KiComboReplay *replay) {
    uint16_t ink[320 * 240] = {0};
    char status[44];
    const unsigned seat = replay->challenge->seat;
    const unsigned hits =
        replay->result ? replay->challenge->hits : ki_desktop.game.combat.commands[seat].hits;
    const char *mode = replay->setup           ? "Slow fireball"
                       : comboTransport.paused ? "Paused"
                       : replay->watching      ? "Replay"
                                               : "Try";
    snprintf(status, sizeof status, "%s  %u/%u hits", mode, hits, replay->challenge->hits);
    text(ink, status, 14, 181, KI_MENU_TEXT, 2);
    const char *help =
        replay->watching ? "ENTER TRY  UP PAUSE  LEFT/RIGHT STEP" : "ENTER RESET   ESC BACK";
    text(ink, help, 14, 195, KI_MENU_TEXT, 2);
    if (replay->watching) {
        text(ink, "DOWN RESTART   ESC BACK", 14, 207, KI_MENU_TEXT, 2);
    }
    uint16_t inputs[KI_COMBO_INPUT_HISTORY];
    const unsigned count = ki_combo_replay_inputs(replay, inputs);
    if (replay->watching) {
        drawComboInputs(ink, inputs, count, 221, count - 1);
    } else {
        drawComboInputs(ink, inputs, count, 207, 0);
        drawComboInputs(ink, replay->history, replay->history_count, 221,
                        replay->history_count - 1);
    }
    memcpy(output, ki_desktop.rgba, ki_desktop.imageWidth * ki_desktop.imageHeight * 4);
    compose(output, ink, 0, 179, 320, 237, 0, true);
}

#ifndef KI_SDL_HOST
/* A separable five-tap Gaussian approximation at the game's native resolution. */
static void blurPauseBackdrop(uint8_t *output) {
    static uint16_t horizontal[sizeof ki_desktop.rgba / 4];
    const unsigned width = ki_desktop.imageWidth, height = ki_desktop.imageHeight;
    for (unsigned y = 0; y < height; ++y) {
        const uint8_t *row = output + y * width * 4;
        for (unsigned x = 0; x < width; ++x) {
            const unsigned left = x ? x - 1 : 0, left2 = x > 1 ? x - 2 : 0;
            const unsigned right = x + 1 < width ? x + 1 : width - 1;
            const unsigned right2 = x + 2 < width ? x + 2 : width - 1;
            horizontal[y * width + x] = row[left2 * 4] + 4 * row[left * 4] + 6 * row[x * 4] +
                                        4 * row[right * 4] + row[right2 * 4];
        }
    }
    for (unsigned y = 0; y < height; ++y) {
        const unsigned above = y ? y - 1 : 0, above2 = y > 1 ? y - 2 : 0;
        const unsigned below = y + 1 < height ? y + 1 : height - 1;
        const unsigned below2 = y + 2 < height ? y + 2 : height - 1;
        for (unsigned x = 0; x < width; ++x) {
            const unsigned center = y * width + x;
            const unsigned sum = horizontal[above2 * width + x] +
                                 4 * horizontal[above * width + x] + 6 * horizontal[center] +
                                 4 * horizontal[below * width + x] + horizontal[below2 * width + x];
            uint8_t *pixel = output + center * 4;
            pixel[0] = pixel[1] = pixel[2] = (sum + 128) >> 8;
        }
    }
}
#endif

const uint8_t *ki_desktop_display_pixels(void) {
    static uint8_t output[sizeof ki_desktop.rgba];
    const KiComboReplay *replay = ki_desktop_combo_replay();
    if (replay) {
        drawComboOverlay(output, replay);
    } else if (page == Extras) {
        drawFmv(output);
    } else if (ki_desktop_menu_active()) {
        memcpy(output, ki_desktop.rgba, ki_desktop.imageWidth * ki_desktop.imageHeight * 4);
        if (liveBackdrop) {
            for (unsigned i = 0; i < ki_desktop.imageWidth * ki_desktop.imageHeight; ++i) {
                uint8_t *pixel = output + i * 4;
                unsigned shade = (77 * pixel[0] + 150 * pixel[1] + 29 * pixel[2]) >> 8;
                pixel[0] = pixel[1] = pixel[2] = shade;
            }
#ifndef KI_SDL_HOST
            blurPauseBackdrop(output);
#endif
        }
    } else if (!drawStatus(output)) {
        return ki_desktop.rgba;
    }
    return output;
}
