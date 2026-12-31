/* The whole game state of a match (KiGame) and the calls that reset it, step
 * it one tick at a time, and save, load and hash it. Steps take either the
 * game's own input or the arcade's raw 14-byte input block. */

#pragma once
#include "core/simulation/simulation.h"
#include "core/combat/combat.h"
#include "core/simulation/animation.h"
#include "core/effects/effects.h"
#include "core/render/palette_commands.h"
#include "core/effects/effect_config.h"
#include "core/render/hud_state.h"
#include "core/render/layered_scene.h"
#include "core/render/canyon_geometry.h"
#include "core/render/projected_scene.h"
#include "core/render/projected_flash.h"
#include "core/ai/cpu_ai_entry.h"
#include "core/ai/cpu_ai_native_globals.h"
#include <stddef.h>

/* Match and scene state. It holds no asset pointers, callbacks, caches or
 * device state, so it can be saved and copied as is. */
typedef struct {
    KiSimulation simulation;
    KiCombatRuntime combat;
    KiAnimationState animation[2];
    KiEffectsState effects;
    KiHudState hud;
    uint16_t previous_held[2];
    KiLayeredScene layered_scene;
    KiCanyonScene canyon_scene;
    KiProjectedScene9 projected_scene;
    KiProjectedScene8 projected_scene8;
    KiProjectedScene7 projected_scene7;
    KiProjectedScene6 projected_scene6;
    KiProjectedFlash projected_flash;
    /* Shared AI state and output, used by the arcade AI mode. */
    KiCpuAiState cpu_ai_state;
    uint8_t cpu_ai_output[14];
    KiCpuAiNativeSharedGlobals cpu_ai_globals;
    /* The packed match clock at 0x84F8, all four bytes. Full-match resets set
     * it and each tick advances it after the actors. A cold reset leaves it
     * zero. Fighter opcodes 73/74 turn zero into one. Time-over handling is
     * elsewhere. */
    uint32_t match_clock; /* arcade 0x84F8 */
    /* Arcade values kept with the packed clock; not frame or session counters. */
    uint32_t clock_counter; /* arcade 0x6224 */
    uint16_t clock_half;    /* arcade 0x84FC */
    /* The arcade's shared movement deltas. They keep their value when nothing
     * moves and are separate from per-actor rates and axes. Only the checked
     * blood routines use them. */
    uint32_t delta_x; /* arcade 0x7B20 */
    uint32_t delta_z; /* arcade 0x7B24 */
    /* Arcade palette-command and effect-config bytes, read by the checked
     * routines and the arcade AI mode. They start at zero, which is not how
     * the arcade initializes them; nothing fills them automatically. */
    KiPaletteCommandState palette_commands;
    KiEffectConfig effect_config;
} KiGame;

typedef struct {
    unsigned group, frame, glow;
} KiFighterVisual;

/* One record per arcade tick. Bits: left/right/up/down/LP/MP/HP/LK/MK/HK.
 * pressed preserves up/attack taps between ticks; rising held edges are derived
 * as well. Left/right/down remain held-state inputs in the current engine. */
typedef struct {
    uint32_t tick;
    uint16_t held[2], pressed[2];
} KiTickInput;

void ki_game_reset(KiGame *);
/* 0x8800c08c..c168: advance the match clock, once per tick after the actors.
 * The flash and tint work at 0x8800c020 before it is done elsewhere. Warning
 * sound 430 is requested before the counter, half and clock stores, which
 * reload their values afterward. Full-match resets call match_setup
 * (0x8800e6d0/e6d8), which leaves 0x84FC alone. warm_clear resets only these
 * clock values and leaves 0x6224 alone. The arcade also runs this clock from
 * a late, Count-driven path at 0x880013c8 before the actors; that path is not
 * modelled. */
void ki_game_arcade_clock_branch(KiGame *, KiSoundSink, void *);
void ki_game_arcade_clock_match_setup(KiGame *);
void ki_game_arcade_clock_warm_clear(KiGame *);

static inline void ki_game_arcade_clock_update_hud(KiGame *game) {
    uint32_t clock = game->match_clock;
    game->hud.timer = 100 * (clock >> 24) + 10 * ((clock >> 16) & 0xff) + ((clock >> 8) & 0xff);
    game->hud.timer_fraction = clock & 0xff;
}

/* Inputs for the working-input selector (0x88002880) for player 0 or 1, as
 * they stand at that player's actor entry (after the other player's actor,
 * if it ran first). A field is marked present only where the game's value
 * matches the arcade's width and update timing: 0x9F10 is
 * cpu_ai_state.reserved[8]; 0x84F8 is the whole match clock; +54 is life_q8
 * (up to 0xFFFF); +E4 is danger (up to 0xFF); 0x9F2C is boss_death_ticks
 * (absent once it saturates at 0xFFFF, where the arcade wraps); 0x8520,
 * 0x8523 and 0x6228 are low bytes; 0x622A is round_loser (below 2); 0x6229 is
 * round_6229; +24 is 02/FE from facing +1/-1. 0x61F4 is
 * separation_distance_q8, present only on non-projected stages with equal
 * depths, where |dx| equals the arcade's sqrtf. The game does not yet set
 * these as the arcade does in a few places (112 at round start, 0x8800e700;
 * the time-over clear at 0x8800225c; the late clock at 0x880013c8). Reads
 * only. */
KiWorkingInputGates ki_game_working_input_gates(const KiGame *, unsigned player);
bool ki_game_reset_characters(KiGame *, unsigned p1, unsigned p2);
/* Full-health reset; cpu_mask bits 0/1 mark CPU players.
 * ki_game_reset_characters is the same with two human players. */
bool ki_game_reset_players(KiGame *, unsigned p1, unsigned p2, unsigned cpu_mask);
/* Restore local fight actors and locks while retaining the current arena and input. */
void ki_game_reset_fight_in_place(KiGame *, unsigned p1, unsigned p2);
void ki_game_snap_camera(KiGame *);
bool ki_game_reset_coliseum_players(KiGame *, unsigned p1, unsigned p2, unsigned cpu_mask);
bool ki_game_reset_canyon_players(KiGame *, unsigned p1, unsigned p2, unsigned cpu_mask);
bool ki_game_reset_castle_rooftop_players_from(KiGame *, unsigned p1, unsigned p2,
                                               unsigned cpu_mask, const KiProjectedMotion *);
bool ki_game_castle_rooftop_scene_init(KiGame *, const KiProjectedScene6 *);
/* Advances the scene; call after the simulation has moved the camera. */
void ki_game_castle_rooftop_scene_tick(KiGame *, int32_t preceding_skew);
bool ki_game_reset_chicago_rooftop_players_from(KiGame *, unsigned p1, unsigned p2,
                                                unsigned cpu_mask, const KiProjectedMotion *);
bool ki_game_chicago_rooftop_scene_init(KiGame *, const KiProjectedScene7 *);
bool ki_game_reset_desert_rooftop_players_from(KiGame *, unsigned p1, unsigned p2,
                                               unsigned cpu_mask, const KiProjectedMotion *);
bool ki_game_desert_rooftop_scene_init(KiGame *, const KiProjectedScene8 *);
bool ki_game_reset_sky_platform_players(KiGame *, unsigned p1, unsigned p2, unsigned cpu_mask);
/* Match reset copies persistent motion before physical setup/single bat boot.
 * NULL is a cold boot. Caller initializes the immutable scene seed before ticks. */
bool ki_game_reset_sky_platform_players_from(KiGame *, unsigned p1, unsigned p2, unsigned cpu_mask,
                                             const KiProjectedMotion *);
bool ki_game_sky_platform_scene_init(KiGame *, const float world[KI_SKY_PLATFORM_POINTS][3],
                                     const int32_t seed[KI_SKY_PLATFORM_POINTS][3]);
/* Mode2 scene lifecycle. Initial data comes from the immutable bank; the first
 * Canyon tick boots a fresh scene if the host has not preserved one. */
bool ki_game_canyon_scene_init(KiGame *, const uint8_t *bank, size_t bytes);
void ki_game_canyon_scene_tick(KiGame *, const uint8_t *bank);
void ki_game_tick(KiGame *, const uint8_t *effect_bank, const KiInput[2]);
/* Returns false without mutation for an out-of-order tick or invalid mask. */
bool ki_game_step(KiGame *, const uint8_t *effect_bank, const KiTickInput *);
/* For tests that replay recorded idle RNG results: -1 keeps the game's own
 * choice, 0..3 replaces a draw. Nothing else is injected. To continue from a
 * checkpoint, continue the recorded stream too. */
bool ki_game_step_idle_choices(KiGame *, const uint8_t *, const KiTickInput *,
                               const int choices[2]);

static inline KiFighterVisual ki_game_visual(const KiGame *g, unsigned p) {
    const KiFighter *f = &g->simulation.fighters[p];
    const KiAnimationState *a = &g->animation[p];
    if (g->combat.finishing.scene.phase > 4 && g->combat.finishing.scene.player == p) {
        return (KiFighterVisual){180, g->combat.players[p].frame, f->action_glow};
    }
    unsigned group = f->action_visual ? f->action_group : a->group;
    return (KiFighterVisual){group, f->action_visual ? f->action_frame : a->frame,
                             f->action_visual ? f->action_glow
                                              : (f->animation >= KI_ANIM_CROUCH ? f->motion_glow
                                                 : f->character == KI_CHARACTER_CINDER
                                                     ? (group ? group : 199)
                                                     : ((f->character == KI_CHARACTER_FULGORE ||
                                                         f->character == KI_CHARACTER_ORCHID) &&
                                                                group == 1
                                                            ? 1
                                                            : 0))};
}

/* Versioned little-endian checkpoints of KiGame. save(NULL, 0) returns the
 * size; a buffer that is too small is left untouched. A failed load changes
 * nothing. Keep the build and data identity with any replay: this is not an
 * arcade save state and may not load in a later build. */
#define KI_GAME_STATE_CAPACITY 98304
size_t ki_game_save(const KiGame *, void *, size_t);
bool ki_game_load(KiGame *, const void *, size_t);
uint32_t ki_game_hash(const KiGame *);
uint32_t ki_game_hash_without_chicago_rooftop_feedback(const KiGame *);

/* For tests that replay recorded particle RNG values as well as idle choices.
 * The caller keeps the stream; no pointer is stored in the game. */
bool ki_game_step_reference(KiGame *, const uint8_t *, const KiTickInput *, const int[2],
                            KiParticleRandom, void *);
/* The same, also sending sound requests to the sink. The sink is not stored. */
bool ki_game_step_sound(KiGame *, const uint8_t *, const KiTickInput *, const int[2],
                        KiParticleRandom, void *, KiSoundSink, void *);
/* A tick driven by the arcade's raw input: input14 is the 14 bytes at
 * 0x88087280 for this tick (words 0 and 4 are held | pressed<<16 in arcade bit
 * order, release halfwords at 8 and 12), after pad sampling and any AI slot.
 * It is copied to cpu_ai_output and stored as is in the history and working
 * input, with nothing derived or masked. The game's own actor code still
 * gets a KiInput, in which opposite directions cancel. Returns false, with
 * nothing changed, for a wrong tick or choice. */
bool ki_game_step_raw(KiGame *, const uint8_t *bank, uint32_t tick, const uint8_t input14[14],
                      const int choices[2], KiParticleRandom, void *, KiSoundSink, void *);
/* ki_game_step_raw, with the selected actors run by the recovered arcade
 * actor code after vertical motion, using the hint and RNG hooks. A bad
 * tick, choice or slot mask fails before any write. Supply either explicit
 * idle choices or the idle draw callback, never both. If an actor reaches code
 * that is not modelled, this returns false after the input, life and
 * physics work already done, before the other actors, collisions and HUD
 * clocks. Check raw_actors->results; do not retry the tick or fall back to
 * the game's own actor code. Restore a checkpoint from before the tick, and
 * the RNG stream with it.
 * The selected actors must not be frozen: a frozen tick is refused before
 * any write, with 0x88002a70 as the stop address. */
bool ki_game_step_raw_actors(KiGame *, const uint8_t *bank, uint32_t tick,
                             const uint8_t input14[14], const int choices[2], KiParticleRandom,
                             void *, KiSoundSink, void *, const KiCombatAiHintHooks *,
                             KiCombatRawActorHooks *);
void ki_game_tick_sound(KiGame *, const uint8_t *, const KiInput[2], KiSoundSink, void *);
