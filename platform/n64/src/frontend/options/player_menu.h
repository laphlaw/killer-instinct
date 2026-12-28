#pragma once
#include <libdragon.h>
#include "runtime/combo_challenges.h"
#include "runtime/practice.h"
#include "runtime/selection.h"

typedef enum {
    KI_PLAYER_CLOSED,
    KI_PLAYER_PAUSE,
    KI_PLAYER_OPTIONS,
    KI_PLAYER_CONTROLS,
    KI_PLAYER_RESET_SCORES,
    KI_PLAYER_MOVES,
    KI_PLAYER_PRACTICE_STAGE,
    KI_PLAYER_TRAINING,
    KI_PLAYER_P2_HEALTH,
    KI_PLAYER_SHORTCUTS,
    KI_PLAYER_COMBO_CHALLENGES,
    KI_PLAYER_BUG_FIXES,
    KI_PLAYER_BUG_FIX_DETAILS,
    KI_PLAYER_GAMEPLAY,
    KI_PLAYER_FIGHTER_COMBOS,
    KI_PLAYER_AUDIO
} KiN64PlayerPage;

typedef enum {
    KI_PLAYER_STAY,
    KI_PLAYER_START_PRACTICE,
    KI_PLAYER_RESTART_PRACTICE,
    KI_PLAYER_HOME,
    KI_PLAYER_CLEAR_SCORES,
    KI_PLAYER_CHANGE_STAGE,
    KI_PLAYER_FIRST_BAR, /* The KiPracticeHealth states, in order. */
    KI_PLAYER_SECOND_BAR,
    KI_PLAYER_ULTRA_READY,
    KI_PLAYER_PRACTICE_DANGER,
    KI_PLAYER_SAVE_POSITION,
    KI_PLAYER_RESTORE_POSITION,
    KI_PLAYER_SELECT_PRACTICE_FIGHTERS,
    KI_PLAYER_WATCH_COMBO
} KiN64PlayerIntent;

typedef struct {
    KiN64PlayerPage page;
    unsigned row, move_page, move_scroll, move_fighter;
    unsigned practice_stage;
    unsigned combo_fighter_row;
    unsigned practice_health[KI_P2_LIFE_BARS];
    bool practice_saved;
    KiPractice practice;
    bool home;
    bool binding; /* Configure controller waits for a button for the selected attack. */
    const char *notice;
} KiN64PlayerMenu;

void ki_n64_player_menu_open(KiN64PlayerMenu *, KiN64PlayerPage, bool home);
KiN64PlayerIntent ki_n64_player_menu_update(KiN64PlayerMenu *, joypad_buttons_t);
KiN64PlayerIntent ki_n64_practice_shortcut(joypad_buttons_t pressed);
unsigned ki_n64_practice_random_stage(uint32_t seed);
void ki_n64_player_menu_draw(const KiN64PlayerMenu *, surface_t *);
void ki_n64_player_menu_draw_home(const KiN64PlayerMenu *, KiSelection *, uint16_t *pixels,
                                  bool rgba);
uint8_t ki_n64_player_attacks(joypad_buttons_t);
bool ki_n64_easy_combo_breakers(void);
uint8_t ki_n64_bug_fixes(void);
bool ki_n64_ladder_alternate_stages(void);
uint8_t ki_n64_cpu_difficulty(void);
uint8_t ki_n64_cpu_breaker_frequency(void);
unsigned ki_n64_tv_overscan(void);
void ki_n64_crt_hud_load(void);
void ki_n64_crt_hud_poll(bool menu_open);
unsigned ki_n64_crt_hud_rows(void);
bool ki_n64_crt_hud_adjust(int direction);
void ki_n64_player_settings_load(void);
void ki_n64_player_settings_poll(void);

typedef struct {
    uint8_t general, fighters;
    uint8_t stage_layers[6];
} KiN64FightSettings;

bool ki_n64_fight_settings_read(KiN64FightSettings *);
bool ki_n64_fight_settings_write(const KiN64FightSettings *);

void ki_n64_combo_record(unsigned fighter, KiComboKind, unsigned hits);
