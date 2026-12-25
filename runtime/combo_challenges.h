#pragma once

#include "core/game/game.h"

enum {
    KI_COMBO_LEGACY_ULTRA_COUNT = 10,
    KI_COMBO_FIGHTER_COUNT = KI_COMBO_LEGACY_ULTRA_COUNT + 1,
    KI_COMBO_CHALLENGE_COUNT = 19,
    KI_COMBO_INPUT_HISTORY = 5
};

typedef enum { KI_COMBO_ULTRA, KI_COMBO_KILLER, KI_COMBO_KIND_COUNT } KiComboKind;

/* Each run starts on a 12-bit tick and holds two 10-bit input masks. */
typedef uint32_t KiComboInputRun;

typedef struct {
    const KiComboInputRun *runs;
    uint16_t count, ticks;
} KiComboTape;

typedef struct {
    KiComboTape tape;
    uint8_t stage, fighters[2], seat, hits;
    uint8_t charge_count, kind;
    int32_t x_q8[2], depth_q8[2], elevation_q8[2];
    uint16_t dummy_life_q8, clock_counter, clock_half;
    uint32_t clock;
} KiComboChallenge;

extern const KiComboChallenge ki_combo_challenges[KI_COMBO_CHALLENGE_COUNT];
unsigned ki_combo_fighter(unsigned fighter_row);
unsigned ki_combo_challenge_count(unsigned fighter_row);
unsigned ki_combo_challenge_index(unsigned fighter_row, unsigned option);
const char *ki_combo_kind_name(KiComboKind);

typedef struct {
    const KiComboChallenge *challenge;
    unsigned tick, end, guide;
    unsigned voice_ticks, flight;
    uint16_t history[KI_COMBO_INPUT_HISTORY];
    uint8_t history_count;
    bool watching, setup, result, complete, failed;
} KiComboReplay;

void ki_combo_replay_reset(KiComboReplay *, KiGame *, const KiComboChallenge *, bool watching,
                           bool play_setup, unsigned voice_ticks);
bool ki_combo_replay_step(KiComboReplay *, KiGame *, const uint8_t *effects, KiTickInput,
                          KiSoundSink, void *);
unsigned ki_combo_replay_inputs(const KiComboReplay *, uint16_t out[KI_COMBO_INPUT_HISTORY]);
void ki_combo_input_label(uint16_t, char out[24]);
unsigned ki_combo_practice_result(const KiGame *, unsigned side, unsigned previous_timer,
                                  KiComboKind *kind);
