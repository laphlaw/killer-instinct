/* Applies practice settings to the fight and provides the fighter move lists. */
#include "practice.h"
#include "session.h"
#include "core/stages.h"
#include <assert.h>

/* The stage list is in menu order. */
static const struct {
    unsigned arena;
    const char *label;
} stages[] = {

#define PRACTICE_STAGE(name, code, id, label) {KI1_STAGE_##name, label},
    KI1_STAGES(PRACTICE_STAGE)
#undef PRACTICE_STAGE
};

enum { STAGE_COUNT = sizeof stages / sizeof *stages };

static unsigned stage_row(unsigned arena) {
    for (unsigned i = 0; i < STAGE_COUNT; ++i) {
        if (stages[i].arena == arena) {
            return i;
        }
    }
    assert(0 && "Unknown KI1 practice arena");
    return 0;
}

const char *ki_practice_stage_label(unsigned arena) {
    return stages[stage_row(arena)].label;
}

unsigned ki_practice_stage_step(unsigned arena, int direction) {
    assert(direction == -1 || direction == 1);
    return stages[(stage_row(arena) + STAGE_COUNT + direction) % STAGE_COUNT].arena;
}

typedef struct {
    const KiPracticeMove *rows;
    unsigned count, specials, enders, finishers;
} MoveList;

#include "practice_moves.inc"

static const char *const fighter_names[] = {"TJ Combo", "Fulgore",       "Sabrewulf", "Jago",
                                            "Orchid",   "Chief Thunder", "Glacius",   "Cinder",
                                            "Riptor",   "Spinal",        "Eyedol"};

_Static_assert(sizeof fighter_names / sizeof *fighter_names == KI_CHARACTER_COUNT,
               "Invalid practice roster");
_Static_assert(sizeof move_lists / sizeof *move_lists == KI_CHARACTER_COUNT,
               "Invalid practice move lists");

void ki_practice_select(KiPractice *practice, unsigned side, unsigned fighter) {
    if (side < 2 && fighter < KI_CHARACTER_COUNT) {
        practice->fighters[side] = fighter;
    }
}

static void set_dummy_life(KiGame *game, bool second_bar, unsigned amount) {
    KiVitalState *life = &game->combat.vitals[1];
    KiHudPlayer *hud = &game->hud.players[1];
    life->second_bar = hud->second_bar = second_bar;
    life->life_q8 = hud->life_q8 = hud->display_q8 = amount;
    game->simulation.fighters[1].zero_life = amount == 0;
}

const char *ki_practice_health_name(KiPracticeHealth health) {
    static const char *const names[KI_P2_HEALTH_STATES] = {
        [KI_P2_FIRST_BAR] = "First life bar",
        [KI_P2_SECOND_BAR] = "Second life bar",
        [KI_P2_ULTRA_READY] = "Ultra ready",
        [KI_P2_DANGER] = "Danger",
    };
    return names[health];
}

unsigned ki_practice_health_step(unsigned percent, int direction) {
    enum { STEP = 5, STEPS = 100 / STEP };

    return ((percent / STEP + STEPS - 1 + direction) % STEPS + 1) * STEP;
}

/* Command predicate E9 admits Ultras at this life. */
enum { FULL_LIFE = 0x7800, ULTRA_LIFE = 0x2000 };

void ki_practice_set_dummy_health(KiGame *game, KiPracticeHealth health,
                                  const unsigned percent[KI_P2_LIFE_BARS]) {
    /* Without life on the second bar, the next combat tick enters the native
     * Danger reaction. */
    const unsigned life = health == KI_P2_DANGER        ? 0
                          : health == KI_P2_ULTRA_READY ? ULTRA_LIFE
                                                        : FULL_LIFE * percent[health] / 100;
    set_dummy_life(game, health != KI_P2_FIRST_BAR, life);
}

bool ki_practice_ultra_ready(const KiPractice *practice) {
    return practice->active && practice->health_second_bar &&
           practice->health_life_q8 == ULTRA_LIFE;
}

bool ki_practice_skips_ultra_victory(const KiPractice *practice, const KiGame *game) {
    return practice->active && practice->auto_refresh && practice->health_life_q8 &&
           game->combat.announcer.ultra_mode == 2 && !game->combat.finishing.type &&
           !game->simulation.stage_fall_ticks && !game->simulation.stage_fall_scene.disabled;
}

bool ki_practice_missed_finisher(const KiPractice *practice, const KiGame *game) {
    const KiCombatRuntime *combat = &game->combat;
    return practice->active && practice->auto_refresh && practice->health_second_bar &&
           !practice->health_life_q8 && combat->result_mode == KI_RESULT_ORDINARY &&
           (combat->finishing.result_owner & 1) && combat->vitals[1].defeated &&
           !combat->finishing.type && !combat->announcer.ultra_mode &&
           !game->simulation.fighters[1].airborne && !game->simulation.stage_fall_ticks &&
           !game->simulation.stage_fall_scene.disabled;
}

void ki_practice_remember_health(KiPractice *practice, const KiGame *game) {
    practice->health_life_q8 = game->combat.vitals[1].life_q8;
    practice->health_second_bar = game->combat.vitals[1].second_bar;
}

void ki_practice_apply_health(const KiPractice *practice, KiGame *game) {
    set_dummy_life(game, practice->health_second_bar, practice->health_life_q8);
}

enum { COMBO_DIGITS_START = 112, COMBO_DIGITS_END = 49 };

void ki_practice_keep_combo_result(KiPractice *practice, const KiAnnouncerState *announcer,
                                   uint32_t hud_tick) {
    const unsigned count = announcer->count[0];
    const bool ultra = announcer->ultra_mode == 2;
    const bool has_hit_count = (count >= 3 && count < 99) || (count >= 103 && count <= 199);
    practice->combo_result_count =
        has_hit_count && (announcer->timer[0] >= COMBO_DIGITS_END || ultra) ? count : 0;
    practice->combo_result_ultra = ultra;
    practice->combo_result_tick = hud_tick;
}

const KiAnnouncerState *ki_practice_combo_hud(const KiPractice *practice, const KiGame *game,
                                              KiAnnouncerState *display) {
    const KiAnnouncerState *announcer = &game->combat.announcer;
    const uint32_t age = game->hud.tick - practice->combo_result_tick;
    if (!practice->active || !practice->combo_result_count ||
        age > COMBO_DIGITS_START - COMBO_DIGITS_END || announcer->timer[0]) {
        return announcer;
    }

    /* The original HUD draws hit digits from timer 112 through 49. Start
     * there at refill so the full result is readable as soon as P2 is back. */
    *display = *announcer;
    display->count[0] = practice->combo_result_count;
    display->timer[0] = COMBO_DIGITS_START - age;
    display->ultra_mode = practice->combo_result_ultra ? 2 : 0;
    return display;
}

bool ki_practice_dummy_fighting(const KiGame *game) {
    const KiCombatRuntime *combat = &game->combat;
    const KiVitalState *life = &combat->vitals[1];
    return combat->result_mode == KI_RESULT_ORDINARY && !combat->finishing.result_owner &&
           !combat->finish_committed && !combat->finishing.type && !combat->announcer.ultra_mode &&
           !life->defeated && !life->danger && life->life_q8 &&
           !game->simulation.stage_fall_ticks && !game->simulation.stage_fall_scene.disabled;
}

KiPracticeRefresh ki_practice_health_refresh(const KiPractice *practice, const KiGame *game) {
    if (!practice->active) {
        return KI_PRACTICE_KEEP_HEALTH;
    }
    const KiCombatRuntime *combat = &game->combat;
    if (combat->result_mode != KI_RESULT_ORDINARY) {
        return ki_session_result_updates_pending(game) ? KI_PRACTICE_KEEP_HEALTH
                                                       : KI_PRACTICE_REFRESH_ROUND;
    }
    if (!practice->auto_refresh) {
        return KI_PRACTICE_KEEP_HEALTH;
    }
    const KiVitalState *life = &combat->vitals[1];
    const KiFighter *dummy = &game->simulation.fighters[1];
    if (combat->finishing.result_owner) {
        return (combat->finishing.result_owner & 1) && !ki_session_result_updates_pending(game)
                   ? KI_PRACTICE_REFRESH_ROUND
                   : KI_PRACTICE_KEEP_HEALTH;
    }
    if (combat->finish_committed || combat->finishing.type || combat->announcer.ultra_mode ||
        combat->round_ticks || combat->freeze_ticks || life->defeated ||
        game->simulation.stage_fall_ticks || game->simulation.stage_fall_scene.disabled) {
        return KI_PRACTICE_KEEP_HEALTH;
    }
    if (life->life_q8 == practice->health_life_q8 &&
        life->second_bar == practice->health_second_bar) {
        return KI_PRACTICE_KEEP_HEALTH;
    }

    /* Danger begins after the last knockdown has resolved. For a live
     * preset, reinitialize the native round before clearing that state. */
    if (life->danger) {
        return practice->health_life_q8 ? KI_PRACTICE_REFRESH_ROUND : KI_PRACTICE_KEEP_HEALTH;
    }
    if (!life->life_q8 || combat->players[1].reaction || combat->guards[1].active ||
        dummy->airborne || dummy->reaction_lock || dummy->reaction_landing ||
        dummy->forced_control) {
        return KI_PRACTICE_KEEP_HEALTH;
    }
    return KI_PRACTICE_REFRESH_HEALTH;
}

const char *ki_practice_clock_name(KiPracticeClock clock) {
    static const char *const names[KI_PRACTICE_CLOCK_MODES] = {
        [KI_PRACTICE_CLOCK_OFF] = "Off",
        [KI_PRACTICE_CLOCK_ON] = "On",
        [KI_PRACTICE_CLOCK_TEN_SECONDS] = "10 Seconds",
    };
    return names[clock];
}

void ki_practice_reset_clock(const KiPractice *practice, KiGame *game) {
    if (game->combat.result_mode != KI_RESULT_ORDINARY) {
        return;
    }
    game->hud.timer = practice->match_clock == KI_PRACTICE_CLOCK_TEN_SECONDS ? 10 : KI_SESSION_TIME;
    game->hud.timer_fraction = 0;
    game->hud.timer_visible = practice->match_clock != KI_PRACTICE_CLOCK_OFF;
}

/* Auto block: the first hit lands. While the attack goes on, the dummy guards
 * whenever it can act; hit stun still lets a true combo through. After a second
 * with no attack and no hit reaction, the next hit lands again. */
enum { AUTO_BLOCK_REST_TICKS = 60 };

static bool auto_block_guards(KiPractice *practice, const KiGame *game, bool threat) {
    const KiCombatRuntime *combat = &game->combat;
    const unsigned hits = combat->vitals[1].received_hits;
    const bool hit = hits > practice->auto_block_hits;
    practice->auto_block_hits = hits; /* A new round counts from zero again. */
    if (hit) {
        practice->auto_block_armed = true;
        practice->auto_block_rest = 0;
    } else if (threat || combat->players[1].reaction) {
        practice->auto_block_rest = 0;
    } else if (practice->auto_block_armed && ++practice->auto_block_rest >= AUTO_BLOCK_REST_TICKS) {
        practice->auto_block_armed = false;
    }
    return practice->auto_block_armed && threat;
}

bool ki_practice_prepare_tick(KiPractice *practice, KiGame *game, KiTickInput *input,
                              KiSoundSink sound, void *context) {
    if (!practice->active) {
        return true;
    }
    input->held[1] = input->pressed[1] = 0;
    KiCombatRuntime *combat = &game->combat;
    const bool ten_seconds = practice->match_clock == KI_PRACTICE_CLOCK_TEN_SECONDS;
    const bool fight_over =
        combat->finishing.result_owner || combat->vitals[0].defeated || combat->vitals[1].defeated;
    if (game->hud.timer_visible && game->hud.timer && !combat->freeze_ticks &&
        !combat->round_ticks && !combat->finish_committed && (!ten_seconds || !fight_over) &&
        ++game->hud.timer_fraction == KI_SESSION_SECOND) {
        game->hud.timer_fraction = 0;
        if (--game->hud.timer == 0 && ten_seconds) {
            const unsigned winner = ki_session_timeout_winner(game, KI_SESSION_VERSUS);
            if (!ki_combat_begin_timeout(combat, &game->simulation, winner, sound, context)) {
                ki_practice_reset_clock(practice, game);
                return false;
            }
            game->match_clock = 0;
        }
    }
    if (combat->result_mode != KI_RESULT_ORDINARY) {
        input->held[0] = input->pressed[0] = 0;
        return true;
    }

    /* Let each move spend or branch on its charge count until it recovers. */
    if (practice->breaker_power && !combat->players[0].active && !combat->freeze_ticks &&
        !combat->round_ticks && !combat->finish_committed) {
        KiActorCommands *commands = &combat->commands[0];
        if (game->simulation.fighters[0].character == KI_CHARACTER_SPINAL) {
            while (commands->charge_count < 5) {
                ++commands->charge_count;
                ki_effects_resource_spawn(&game->effects, &game->simulation, 0,
                                          commands->charge_count);
            }
        } else if (commands->charge_count < 3) {
            commands->charge_count = 3;
        }
    }

    enum { LEFT = 1, RIGHT = 2, UP = 4, DOWN = 8 };

    const KiFighter *dummy = &game->simulation.fighters[1];
    const KiGuardState *guard = &game->combat.guards[1];
    const unsigned away = dummy->facing > 0 ? LEFT : RIGHT;
    switch (practice->dummy) {
    case KI_DUMMY_CROUCH:
        input->held[1] = DOWN;
        break;
    case KI_DUMMY_JUMP:
        if (!dummy->airborne) {
            input->held[1] = input->pressed[1] = UP;
        }
        break;
    case KI_DUMMY_BLOCK:
        input->held[1] = away;
        break;
    case KI_DUMMY_AUTO_BLOCK:
        if (auto_block_guards(practice, game, guard->source && guard->ticks)) {
            input->held[1] =
                away |
                (ki_combat_threat_crouch(&game->combat, &game->simulation, &game->effects, 1) ? DOWN
                                                                                              : 0);
        }
        break;
    default:
        break;
    }
    if (practice->dummy != KI_DUMMY_AUTO_BLOCK) {
        practice->auto_block_hits = combat->vitals[1].received_hits;
        practice->auto_block_armed = false;
    }
    /* The recovered input and finisher gates require a live packed clock. */
    if (game->match_clock > 1) {
        ki_game_arcade_clock_match_setup(game);
    }
    return true;
}

const char *ki_practice_fighter_name(unsigned fighter) {
    return fighter < KI_CHARACTER_COUNT ? fighter_names[fighter] : NULL;
}

unsigned ki_practice_move_count(unsigned fighter) {
    return fighter < KI_CHARACTER_COUNT ? move_lists[fighter].count : 0;
}

const KiPracticeMove *ki_practice_move(unsigned fighter, unsigned index) {
    return index < ki_practice_move_count(fighter) ? &move_lists[fighter].rows[index] : NULL;
}

unsigned ki_practice_move_range(unsigned fighter, KiPracticeMoveSection section, unsigned *first) {
    *first = 0;
    if (fighter >= KI_CHARACTER_COUNT) {
        return 0;
    }
    const MoveList *list = &move_lists[fighter];
    switch (section) {
    case KI_MOVE_SPECIAL:
        return list->specials;
    case KI_MOVE_ENDER:
        *first = list->specials;
        return list->enders;
    case KI_MOVE_FINISHER:
        *first = list->specials + list->enders;
        return list->finishers;
    case KI_MOVE_NO_MERCY:
        *first = list->specials + list->enders + list->finishers;
        return list->count - *first;
    default:
        return 0;
    }
}

KiPracticeMovePage ki_practice_move_page(unsigned fighter, unsigned index) {
    KiPracticeMovePage page = {0};
    for (KiPracticeMoveSection section = KI_MOVE_SPECIAL; section < KI_MOVE_SECTIONS; ++section) {
        unsigned first;
        const unsigned count = ki_practice_move_range(fighter, section, &first);
        if (!count) {
            continue;
        }
        if (index == page.pages) {
            page.section = section;
            page.first = first;
            page.count = count;
        }
        ++page.pages;
    }
    return page;
}

const char *ki_practice_move_section_name(KiPracticeMoveSection section) {
    static const char *const names[KI_MOVE_SECTIONS] = {
        [KI_MOVE_SPECIAL] = "Special Moves",
        [KI_MOVE_ENDER] = "Enders",
        [KI_MOVE_FINISHER] = "Finishers",
        [KI_MOVE_NO_MERCY] = "No Mercy",
    };
    return (unsigned)section < KI_MOVE_SECTIONS ? names[section] : NULL;
}
