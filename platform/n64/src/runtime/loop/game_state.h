#pragma once
/* The running game: the fight, the menus and the settings of the debug menu.
 * tests/startup_values.json locks the values it boots with. Do not initialise
 * what starts at zero: moving zeroed memory into the initialised data made
 * heavy-blood scenes slower in Ares. */

static KiGame game;
static KiN64LocalPlayers local_players;

static KiN64Frontend frontend;
static KiStageWorkspace stage_workspace;
/* The arena in use, and the one for fights that the ladder does not choose. */
static unsigned arena = KI1_STAGE_MOUNTAIN_TEMPLE, manual_arena = KI1_STAGE_MOUNTAIN_TEMPLE;
static unsigned characters[2] = {KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE};
static bool cpu_p2;
/* Private comparison switch: Z+C-right disables audio generation and DAC feed.
 * Gameplay, sound-event production and simulation ticks continue unchanged. */
static bool audio_enabled = true;
static bool options_open, freeze_background;
static bool show_fps;
static bool fps_cache_fast = true;
static bool background_coarse = false;
#include "platform/n64/src/render/fighters/fighter_draw_controls.h"
/* Request only: the renderer latches it at draw_begin before both prepares. */
static unsigned fighter_draw_mode = KI_FIGHTER_DRAW_FAST_FULL;

unsigned ki_n64_fighter_draw_mode_get(void) {
    return fighter_draw_mode;
}

static bool show_combo_announcements = true;
/* User-selected startup policy; still selectable in the menu. */
static bool glacius_glow_on = true;
/* User-selected ambient-only startup policy. */
static bool cinder_ambient_half = true;
/* Request nearest whole-pixel sampling. See platform/n64/optimizations.md#n64-01. */
static bool bg_sample_fast = true;

/* What the log last said about background sampling. */
static struct {
    unsigned active, arena;
} sampling_report = {~0u, ~0u};

/* Where the background stopped when it was frozen. */
static unsigned frozen_scroll, frozen_arena = ~0u;

static unsigned options_row;

/* The FPS counter's current window and last result. */
static struct {
    uint64_t window;
    unsigned frames, tenths;
} fps;

/* The arcade's recovered CPU player. */
static KiArcadeAi original_cpu;
static KiCpuAiDifficultyState cpu_difficulty;
static unsigned effective_held[2]; /* the input the last tick used */
static KiSimulation *const simulation = &game.simulation;

static volatile unsigned vi_count;

static void vi(void) {
    ++vi_count;
}

/* Time spent in synchronous loads, which the loop's clock skips. */
uint64_t ki_io_pause_ticks;

static void pump_audio(void) {
    if (audio_enabled) {
        ki_n64_audio_pump();
    }
}

/* The debug menu stops the game's sound. */
static void pump_game_audio(void) {
    if (audio_enabled && !options_open) {
        ki_n64_audio_pump();
    }
}
