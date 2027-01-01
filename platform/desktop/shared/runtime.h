#pragma once
#include "runtime/combo_challenges.h"

/* Private contract between the desktop runtime and its window/input hosts. */
#include "app.h"
#include "app_options.h"
#include "controls.h"
#include "platform/desktop/game/audio.h"
#include "crash_diagnostics.h"
#include "platform/desktop/game/endurance.h"
#include "runtime/arcade_ai.h"
#include "runtime/practice.h"
#include "records_store.h"
#include "runtime/selection.h"
#include "runtime/session.h"
#include "platform/desktop/game/stage.h"

#ifdef KI_SDL_HOST
#include <SDL.h>

enum { KI_DESKTOP_KEY_COUNT = SDL_NUM_SCANCODES };
#else
#import <Cocoa/Cocoa.h>
#include "platform/desktop/macos/presentation_settings.h"

enum { KI_DESKTOP_KEY_COUNT = 128 };
#endif

typedef enum { LocalPickerClosed, LocalPickerLab, LocalPickerPractice } LocalPicker;

typedef struct {
    KiAppOptions options;
    KiGame game;
    KiSession session;
    KiSelection selection;
    KiEndurance endurance;
    KiPractice practice;
    KiArcadeAi arcadeCpu;
    KiRecords cabinetRecords;
    uint8_t rgba[1280 * 720 * 4];
    unsigned imageWidth, imageHeight;
    unsigned manualStage, totalTicks;
    uint8_t arcadeDifficultySetting;
    uint8_t arcadeBreakerFrequency;
    uint8_t bugFixes;
    bool easyComboBreakers, bilinearFiltering;
    unsigned held[2], edges[2], previous[2];
    bool keys[KI_DESKTOP_KEY_COUNT];
    bool paused, boxes;
    bool startRequested, backRequested, audioEnabled;
    bool controllerStart[2];
#ifndef KI_SDL_HOST
    KiPresentationSettings *presentationSettings;
#endif
    LocalPicker localPicker;
    KiSession pickerSession;
    KiControls controls;
} KiDesktopRuntime;

extern KiDesktopRuntime ki_desktop;
extern const char *const ki_desktop_character_names[];

int ki_desktop_run_window(void);
unsigned ki_desktop_keyboard(unsigned player);
void ki_desktop_log_presentation(void);
bool ki_desktop_enhanced_gameplay(void);
void ki_desktop_toggle_bug_fix(uint8_t flag);
void ki_desktop_render(void);
void ki_desktop_tick(void);
void ki_desktop_finish(void);
/* Saves a checkpoint when --checkpoint DIR holds a file named request. */
void ki_desktop_checkpoint_poll(void);
void ki_desktop_reset(void);
void ki_desktop_reset_from_input(void);
void ki_desktop_reset_scene(bool clear);
/* Changes Player 2's life where they are, or after a quick reset if a knockout
 * or finish is under way. */
void ki_desktop_set_practice_health(KiPracticeHealth, const unsigned percent[KI_P2_LIFE_BARS]);
void ki_desktop_restart_arcade(void);
void ki_desktop_return_to_arcade(KiSessionPhase destination);
void ki_desktop_begin_arcade_run(void);
void ki_desktop_ensure_cabinet_records(void);
void ki_desktop_ensure_session_media(void);
void ki_desktop_clear_input(void);
void ki_desktop_save_controls(void);
void ki_desktop_restore_controls(unsigned player);
void ki_desktop_select_stage(unsigned stage);
bool ki_desktop_is_arcade(void);
bool ki_desktop_cpu_driven(void);
bool ki_desktop_cabinet_demo(void);
KiArcadeAi *ki_desktop_current_cpu(void);

#ifndef KI_SDL_HOST
CGImageRef ki_desktop_copy_image(const uint8_t *pixels, unsigned width, unsigned height);
#endif
void ki_desktop_begin_local_picker(LocalPicker picker);
void ki_desktop_finish_local_picker(bool confirmed);
void ki_desktop_step_local_picker(void);
void ki_desktop_request_session_start(unsigned player);
void ki_desktop_clear_menu_input(void);
void ki_desktop_select_arcade(bool quitting);
bool ki_desktop_stage_available(int stage);
void ki_desktop_jump_stage(int stage);

typedef enum {
    KI_TITLE_UP,
    KI_TITLE_DOWN,
    KI_TITLE_LEFT,
    KI_TITLE_RIGHT,
    KI_TITLE_SELECT,
    KI_TITLE_BACK,
} KiDesktopTitleCommand;

typedef enum {
    KI_TITLE_HANDLED,
    KI_TITLE_PRACTICE,
    KI_TITLE_EXTRAS,
    KI_TITLE_OPTIONS
} KiDesktopTitleAction;

bool ki_desktop_title_active(void);
KiDesktopTitleAction ki_desktop_title_command(KiDesktopTitleCommand command, unsigned player);
KiDesktopTitleAction ki_desktop_title_click(double x, double y);

bool ki_desktop_fmv_has_eyedol_ending(void);
bool ki_desktop_fmv_draw(unsigned clip, unsigned character, unsigned tick, uint16_t *pixels);
void ki_desktop_fmv_audio(unsigned clip, unsigned character, unsigned tick);
void ki_desktop_fmv_stop_sound(void);

/* A temporary fight whose source and transport are owned by Practice. */
const KiComboReplay *ki_desktop_combo_replay(void);
bool ki_desktop_combo_watch(unsigned row);
void ki_desktop_combo_back(void);
void ki_desktop_combo_restart(bool watching);
void ki_desktop_combo_seek(int direction);
bool ki_desktop_combo_completed(const KiComboChallenge *challenge);
