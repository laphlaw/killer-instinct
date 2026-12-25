#pragma once
#include "core/game/game.h"

const char *ki_practice_stage_label(unsigned arena);
unsigned ki_practice_stage_step(unsigned arena, int direction);

typedef enum {
    KI_DUMMY_STAND,
    KI_DUMMY_CROUCH,
    KI_DUMMY_JUMP,
    KI_DUMMY_BLOCK,
    KI_DUMMY_AUTO_BLOCK,
    KI_DUMMY_BEHAVIORS
} KiPracticeDummy;

typedef enum {
    KI_PRACTICE_CLOCK_OFF,
    KI_PRACTICE_CLOCK_ON,
    KI_PRACTICE_CLOCK_TEN_SECONDS,
    KI_PRACTICE_CLOCK_MODES
} KiPracticeClock;

/* The life Player 2 can be given. The two life bars take a percentage. */
typedef enum {
    KI_P2_FIRST_BAR,
    KI_P2_SECOND_BAR,
    KI_P2_ULTRA_READY,
    KI_P2_DANGER,
    KI_P2_HEALTH_STATES,
    KI_P2_LIFE_BARS = KI_P2_ULTRA_READY
} KiPracticeHealth;

typedef struct {
    unsigned fighters[2];
    KiPracticeDummy dummy;
    KiPracticeClock match_clock;
    unsigned health_life_q8;
    bool active, auto_refresh, health_second_bar, breaker_power;
    uint8_t combo_result_count;
    bool combo_result_ultra;
    uint32_t combo_result_tick;
    /* Auto block guards only after the dummy takes a hit, until it rests. */
    unsigned auto_block_hits, auto_block_rest;
    bool auto_block_armed;
} KiPractice;

typedef enum {
    KI_PRACTICE_KEEP_HEALTH,
    KI_PRACTICE_REFRESH_HEALTH,
    KI_PRACTICE_REFRESH_ROUND
} KiPracticeRefresh;

typedef struct {
    const char *name;
    const char *input;
} KiPracticeMove;

typedef enum {
    KI_MOVE_SPECIAL,
    KI_MOVE_ENDER,
    KI_MOVE_FINISHER,
    KI_MOVE_NO_MERCY,
    KI_MOVE_SECTIONS
} KiPracticeMoveSection;

void ki_practice_select(KiPractice *, unsigned side, unsigned fighter);
/* Whether Player 2 is still in the fight, with no knockout or finish under way,
 * so that their life can change without restarting the round. */
bool ki_practice_dummy_fighting(const KiGame *);
const char *ki_practice_health_name(KiPracticeHealth);
/* The next percentage for a life bar: 5 to 100 in steps of 5, wrapping. */
unsigned ki_practice_health_step(unsigned percent, int direction);
void ki_practice_set_dummy_health(KiGame *, KiPracticeHealth,
                                  const unsigned percent[KI_P2_LIFE_BARS]);
void ki_practice_remember_health(KiPractice *, const KiGame *);
void ki_practice_apply_health(const KiPractice *, KiGame *);
void ki_practice_keep_combo_result(KiPractice *, const KiAnnouncerState *, uint32_t hud_tick);
const KiAnnouncerState *ki_practice_combo_hud(const KiPractice *, const KiGame *,
                                              KiAnnouncerState *);
KiPracticeRefresh ki_practice_health_refresh(const KiPractice *, const KiGame *);
bool ki_practice_ultra_ready(const KiPractice *);
/* An Ultra with Auto Refresh on: refill Player 2 instead of showing the result. */
bool ki_practice_skips_ultra_victory(const KiPractice *, const KiGame *);
/* Player 2 was set to Danger and went down without a finisher: start again. */
bool ki_practice_missed_finisher(const KiPractice *, const KiGame *);
const char *ki_practice_clock_name(KiPracticeClock);
void ki_practice_reset_clock(const KiPractice *, KiGame *);
bool ki_practice_prepare_tick(KiPractice *, KiGame *, KiTickInput *, KiSoundSink, void *);
const char *ki_practice_fighter_name(unsigned fighter);
unsigned ki_practice_move_count(unsigned fighter);
const KiPracticeMove *ki_practice_move(unsigned fighter, unsigned index);
unsigned ki_practice_move_range(unsigned fighter, KiPracticeMoveSection section, unsigned *first);
const char *ki_practice_move_section_name(KiPracticeMoveSection section);

/* Move lists show one non-empty section per page. */
typedef struct {
    KiPracticeMoveSection section;
    unsigned first, count, pages;
} KiPracticeMovePage;

/* Returns page index of the fighter's move list. pages is always the page
 * count; the other fields are zero when index is past the last page. */
KiPracticeMovePage ki_practice_move_page(unsigned fighter, unsigned index);
