/* Replays recorded inputs and tracks results for Practice Combo Challenges. */
#include "runtime/combo_challenges.h"
#include "core/stages.h"
#include <string.h>

enum { COMBO_PAD_BITS = 10, COMBO_PAD_MASK = (1 << COMBO_PAD_BITS) - 1 };

#define RUN(tick, p1, p2) ((uint32_t)(tick) << (2 * COMBO_PAD_BITS) | (p2) << COMBO_PAD_BITS | (p1))
#include "combo_challenge_inputs.inc"
#undef RUN

#define TAPE(inputs, ticks) {inputs, sizeof inputs / sizeof *inputs, ticks}
const KiComboChallenge ki_combo_challenges[KI_COMBO_CHALLENGE_COUNT] = {
    {
        .tape = TAPE(orchid, 1272),
        .stage = KI1_STAGE_CASTLE_INTERIOR,
        .fighters = {KI_CHARACTER_ORCHID, KI_CHARACTER_SABREWULF},
        .seat = 0,
        .hits = 63,
        .charge_count = 4,
        .x_q8 = {40960, 76800},
        .dummy_life_q8 = 28000,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(thunder, 3048),
        .stage = KI1_STAGE_CHICAGO_ROOFTOP,
        .fighters = {KI_CHARACTER_THUNDER, KI_CHARACTER_EYEDOL},
        .seat = 0,
        .hits = 62,
        .x_q8 = {32598, 70250},
        .depth_q8 = {42539, 74133},
        .dummy_life_q8 = 22500,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(tj_combo, 1563),
        .stage = KI1_STAGE_CANYON,
        .fighters = {KI_CHARACTER_EYEDOL, KI_CHARACTER_COMBO},
        .seat = 1,
        .hits = 55,
        .charge_count = 3,
        .x_q8 = {-147745, -133282},
        .elevation_q8 = {3761, 1567},
        .dummy_life_q8 = 22000,
        .clock_counter = 749,
        .clock_half = 8704,
        .clock = 0x0009010b,
    },
    {
        .tape = TAPE(fulgore, 1751),
        .stage = KI1_STAGE_CANYON,
        .fighters = {KI_CHARACTER_FULGORE, KI_CHARACTER_FULGORE},
        .seat = 0,
        .hits = 50,
        .charge_count = 3,
        .x_q8 = {106433, 124849},
        .elevation_q8 = {968, 5450},
        .dummy_life_q8 = 30720,
        .clock_counter = 2501,
        .clock_half = 8704,
        .clock = 0x00060622,
    },
    {
        .tape = TAPE(cinder, 1499),
        .stage = KI1_STAGE_MOUNTAIN_TEMPLE,
        .fighters = {KI_CHARACTER_CINDER, KI_CHARACTER_GLACIUS},
        .seat = 0,
        .hits = 49,
        .charge_count = 3,
        .x_q8 = {43008, 92160},
        .dummy_life_q8 = 21500,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(glacius, 1461),
        .stage = KI1_STAGE_ALTAR,
        .fighters = {KI_CHARACTER_GLACIUS, KI_CHARACTER_RIPTOR},
        .seat = 0,
        .hits = 45,
        .charge_count = 3,
        .x_q8 = {43008, 92160},
        .dummy_life_q8 = 25000,
        .clock_counter = 6760,
        .clock_half = 8704,
        .clock = 0x00000623,
    },
    {
        .tape = TAPE(jago, 1210),
        .stage = KI1_STAGE_INDUSTRIAL_WAREHOUSE,
        .fighters = {KI_CHARACTER_JAGO, KI_CHARACTER_EYEDOL},
        .seat = 0,
        .hits = 39,
        .x_q8 = {43008, 92160},
        .dummy_life_q8 = 19500,
        .clock_counter = 6487,
        .clock_half = 8704,
        .clock = 0x00010018,
    },
    {
        .tape = TAPE(sabrewulf, 914),
        .stage = KI1_STAGE_MOUNTAIN_TEMPLE,
        .fighters = {KI_CHARACTER_SABREWULF, KI_CHARACTER_COMBO},
        .seat = 0,
        .hits = 39,
        .charge_count = 3,
        .x_q8 = {43008, 92160},
        .dummy_life_q8 = 29696,
        .clock_counter = 6806,
        .clock_half = 8704,
        .clock = 0x0000053c,
    },
    {
        .tape = TAPE(spinal, 1213),
        .stage = KI1_STAGE_CANYON,
        .fighters = {KI_CHARACTER_SPINAL, KI_CHARACTER_THUNDER},
        .seat = 0,
        .hits = 36,
        .charge_count = 3,
        .x_q8 = {-130816, -147456},
        .elevation_q8 = {961, 3702},
        .dummy_life_q8 = 26500,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(riptor, 1127),
        .stage = KI1_STAGE_CHICAGO_ALLEY,
        .fighters = {KI_CHARACTER_RIPTOR, KI_CHARACTER_COMBO},
        .seat = 0,
        .hits = 35,
        .charge_count = 3,
        .x_q8 = {43008, 92160},
        .dummy_life_q8 = 29000,
        .clock_counter = 6732,
        .clock_half = 8704,
        .clock = 0x0000063f,
    },
    {
        .tape = TAPE(cinder_killer, 436),
        .stage = KI1_STAGE_CASTLE_ENTRANCE,
        .fighters = {KI_CHARACTER_CINDER, KI_CHARACTER_CINDER},
        .seat = 0,
        .hits = 20,
        .charge_count = 3,
        .kind = KI_COMBO_KILLER,
        .x_q8 = {1072 * 256, 1132 * 256},
        .dummy_life_q8 = 30720,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(tj_combo_killer, 633),
        .stage = KI1_STAGE_CHICAGO_ALLEY,
        .fighters = {KI_CHARACTER_COMBO, KI_CHARACTER_COMBO},
        .seat = 0,
        .hits = 27,
        .charge_count = 3,
        .kind = KI_COMBO_KILLER,
        .x_q8 = {265 * 256, 320 * 256},
        .dummy_life_q8 = 30720,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(orchid_killer, 750),
        .stage = KI1_STAGE_CASTLE_INTERIOR,
        .fighters = {KI_CHARACTER_ORCHID, KI_CHARACTER_SABREWULF},
        .seat = 0,
        .hits = 37,
        .kind = KI_COMBO_KILLER,
        .charge_count = 4,
        .x_q8 = {40960, 76800},
        .dummy_life_q8 = 30720,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(thunder_killer, 791),
        .stage = KI1_STAGE_CHICAGO_ROOFTOP,
        .fighters = {KI_CHARACTER_THUNDER, KI_CHARACTER_EYEDOL},
        .seat = 0,
        .hits = 24,
        .kind = KI_COMBO_KILLER,
        .x_q8 = {32598, 70250},
        .depth_q8 = {42539, 74133},
        .dummy_life_q8 = 30720,
        .clock_counter = 1,
        .clock_half = 256,
        .clock = 0x000909bf,
    },
    {
        .tape = TAPE(jago_killer, 744),
        .stage = KI1_STAGE_INDUSTRIAL_WAREHOUSE,
        .fighters = {KI_CHARACTER_JAGO, KI_CHARACTER_EYEDOL},
        .seat = 0,
        .hits = 20,
        .kind = KI_COMBO_KILLER,
        .x_q8 = {43008, 92160},
        .dummy_life_q8 = 30720,
        .clock_counter = 6487,
        .clock_half = 8704,
        .clock = 0x00010018,
    },
    {
        .tape = TAPE(eyedol_killer, 3015),
        .stage = KI1_STAGE_ALTAR,
        .fighters = {KI_CHARACTER_EYEDOL, KI_CHARACTER_RIPTOR},
        .seat = 0,
        .hits = 80,
        .kind = KI_COMBO_KILLER,
        .x_q8 = {560 * 256, 624 * 256},
        .dummy_life_q8 = 10752,
        .clock_counter = 1,
        .clock = 0x000909c0,
    },
    {
        .tape = TAPE(riptor_killer, 493),
        .stage = KI1_STAGE_INDUSTRIAL_WAREHOUSE,
        .fighters = {KI_CHARACTER_RIPTOR, KI_CHARACTER_EYEDOL},
        .seat = 0,
        .hits = 20,
        .kind = KI_COMBO_KILLER,
        .charge_count = 3,
        .x_q8 = {380 * 256, 550 * 256},
        .dummy_life_q8 = 30720,
        .clock_counter = 1,
        .clock_half = 0,
        .clock = 0x000909c0,
    },
    {
        .tape = TAPE(sabrewulf_killer, 616),
        .stage = KI1_STAGE_MOUNTAIN_TEMPLE,
        .fighters = {KI_CHARACTER_SABREWULF, KI_CHARACTER_COMBO},
        .seat = 0,
        .hits = 24,
        .kind = KI_COMBO_KILLER,
        .charge_count = 3,
        .x_q8 = {490 * 256, 679 * 256},
        .dummy_life_q8 = 30720,
        .clock_counter = 1,
        .clock_half = 0,
        .clock = 0x000909c0,
    },
    {
        .tape = TAPE(spinal_killer, 719),
        .stage = KI1_STAGE_ALTAR,
        .fighters = {KI_CHARACTER_SPINAL, KI_CHARACTER_THUNDER},
        .seat = 0,
        .hits = 23,
        .kind = KI_COMBO_KILLER,
        .charge_count = 5,
        .x_q8 = {465 * 256, 624 * 256},
        .elevation_q8 = {0, 0},
        .dummy_life_q8 = 30720,
        .clock_counter = 1,
        .clock_half = 0,
        .clock = 0x000909c0,
    },
};

static const KiComboChallenge fulgore_launch = {
    .tape = TAPE(fulgore_setup, 770),
    .stage = KI1_STAGE_CANYON,
    .fighters = {KI_CHARACTER_FULGORE, KI_CHARACTER_FULGORE},
    .seat = 0,
    .hits = 50,
    .x_q8 = {14286, 75445},
    .elevation_q8 = {16524, 153254},
    .dummy_life_q8 = 18592,
    .clock_counter = 450,
    .clock_half = 8704,
    .clock = 0x0009051a,
};
#undef TAPE

unsigned ki_combo_fighter(unsigned fighter_row) {
    if (fighter_row == KI_COMBO_LEGACY_ULTRA_COUNT) {
        return KI_CHARACTER_EYEDOL;
    }
    const KiComboChallenge *primary = &ki_combo_challenges[fighter_row];
    return primary->fighters[primary->seat];
}

unsigned ki_combo_challenge_index(unsigned fighter_row, unsigned option) {
    if (fighter_row < KI_COMBO_LEGACY_ULTRA_COUNT) {
        if (!option) {
            return fighter_row;
        }
        --option;
    }
    const unsigned fighter = ki_combo_fighter(fighter_row);
    for (unsigned i = KI_COMBO_LEGACY_ULTRA_COUNT; i < KI_COMBO_CHALLENGE_COUNT; ++i) {
        const KiComboChallenge *challenge = &ki_combo_challenges[i];
        if (challenge->fighters[challenge->seat] == fighter && option-- == 0) {
            return i;
        }
    }
    return KI_COMBO_CHALLENGE_COUNT;
}

unsigned ki_combo_challenge_count(unsigned fighter_row) {
    unsigned count = 0;
    while (ki_combo_challenge_index(fighter_row, count) < KI_COMBO_CHALLENGE_COUNT) {
        ++count;
    }
    return count;
}

const char *ki_combo_kind_name(KiComboKind kind) {
    return kind == KI_COMBO_KILLER ? "Killer Combo" : "Ultra Combo";
}

static void start_segment(KiGame *game, const KiComboChallenge *segment) {
    KiSimulation *simulation = &game->simulation;
    ki_game_reset_fight_in_place(game, segment->fighters[0], segment->fighters[1]);
    simulation->tick = segment->clock_counter == 1 ? 0 : segment->clock_counter;
    const unsigned seat = segment->seat;
    const unsigned dummy = seat ^ 1;
    const int facing = segment->x_q8[0] <= segment->x_q8[1] ? 1 : -1;
    for (unsigned i = 0; i < 2; ++i) {
        KiFighter *fighter = &simulation->fighters[i];
        fighter->x_q8 = segment->x_q8[i];
        fighter->depth_q8 = segment->depth_q8[i];
        fighter->elevation_q8 = segment->elevation_q8[i];
        fighter->ground_q8 = ki_simulation_ground(simulation, i);
        fighter->facing = i ? -facing : facing;
    }
    game->combat.vitals[seat].life_q8 = 0x7800;
    game->combat.vitals[seat].second_bar = game->combat.vitals[seat].score = 0;
    game->hud.players[seat].life_q8 = game->hud.players[seat].display_q8 = 0x7800;
    game->hud.players[seat].second_bar = game->hud.players[seat].score = 0;
    const bool second_bar = segment->kind == KI_COMBO_ULTRA;
    game->combat.vitals[dummy].second_bar = second_bar;
    game->combat.vitals[dummy].life_q8 = segment->dummy_life_q8;
    game->hud.players[dummy].life_q8 = game->hud.players[dummy].display_q8 = segment->dummy_life_q8;
    game->hud.players[dummy].second_bar = second_bar;
    game->combat.commands[seat].charge_count = segment->charge_count;
    game->combat.round_ticks = 0;
    game->combat.easy_combo_breakers = false;
    game->match_clock = segment->clock;
    game->clock_counter = segment->clock_counter;
    game->clock_half = segment->clock_half;
    game->previous_held[0] = game->previous_held[1] = 0;
    memset(&game->combat.input, 0, sizeof game->combat.input);

    if (segment == &fulgore_launch) {
        /* Start with the dummy in the recorded airborne recovery, before the launch. */
        KiFighter *fighter = &simulation->fighters[1];
        fighter->airborne = true;
        fighter->shadow_height_q8 = 169282;
        fighter->velocity_y_q8 = -1132;
        fighter->impact_speed_q8 = 318;
        fighter->impact_decay_q8 = 5;
        fighter->impact_direction = 1;
        game->combat.floor_refresh[0] = 20;
        game->combat.players[1] = (KiCombatState){
            .script = 0x8805fefc, .timer_q8 = 270, .group = 55, .frame = 10, .active = 1};
    } else if (segment->fighters[seat] == KI_CHARACTER_FULGORE) {
        /* Try can start with the reflected shot already approaching the trap. */
        game->combat.attacks[2] = (KiAttack){
            .owner = 4, .life = 240, .type = 40, .points = {25, 51, 26, 70, 234, 68, 233, 50}};
        game->effects.actors[4] = (KiEffect){
            .x = 102814,
            .y = 13907,
            .z = 68608,
            .scale = 4273,
            .dx = 256,
            .speed = 42,
            .timer = 512,
            .pc = 0x88060ec6,
            .group = 74,
            .frame = 1,
            .type = 18,
            .script = 65,
            .facing = 1,
            .character = KI_CHARACTER_FULGORE,
            .flags = 4,
            .glow = 74,
            .kind = 1,
            .style = 176,
            .attack_class = 19,
            .combo_class = 19,
            .attack_slot = 3,
        };
    }
    ki_game_snap_camera(game);
    ki_simulation_project(simulation);
    memcpy(simulation->prior_fighters, simulation->fighters, sizeof simulation->fighters);
    ki_game_arcade_clock_update_hud(game);
}

void ki_combo_replay_reset(KiComboReplay *replay, KiGame *game, const KiComboChallenge *challenge,
                           bool watching, bool play_setup, unsigned voice_ticks) {
    *replay = (KiComboReplay){.challenge = challenge,
                              .watching = watching,
                              .voice_ticks = voice_ticks,
                              .setup = play_setup && challenge->fighters[challenge->seat] ==
                                                         KI_CHARACTER_FULGORE};
    start_segment(game, replay->setup ? &fulgore_launch : challenge);
}

static const KiComboTape *current_tape(const KiComboReplay *replay) {
    return replay->setup ? &fulgore_launch.tape : &replay->challenge->tape;
}

static unsigned run_start(KiComboInputRun run) {
    return run >> (2 * COMBO_PAD_BITS);
}

static uint16_t run_input(KiComboInputRun run, unsigned seat) {
    return (run >> (seat * COMBO_PAD_BITS)) & COMBO_PAD_MASK;
}

static unsigned run_at(const KiComboTape *tape, unsigned tick) {
    unsigned first = 0, end = tape->count;
    while (end - first > 1) {
        const unsigned middle = (first + end) / 2;
        if (run_start(tape->runs[middle]) <= tick) {
            first = middle;
        } else {
            end = middle;
        }
    }
    return first;
}

static bool input_change(uint16_t held, uint16_t previous) {
    return (held & ~previous) || ((held & 15) && ((held ^ previous) & 15));
}

static unsigned next_input(const KiComboTape *tape, unsigned run, unsigned seat) {
    uint16_t previous = run ? run_input(tape->runs[run - 1], seat) : 0;
    for (; run < tape->count; ++run) {
        uint16_t held = run_input(tape->runs[run], seat);
        if (input_change(held, previous)) {
            break;
        }
        previous = held;
    }
    return run;
}

static bool slow_fireball_in_flight(const KiGame *game) {
    for (unsigned i = 0; i < sizeof game->effects.actors / sizeof *game->effects.actors; ++i) {
        const KiEffect *effect = &game->effects.actors[i];
        if (effect->type == 18 && effect->character == KI_CHARACTER_FULGORE && effect->owner == 0 &&
            effect->kind == 1 && effect->group == 74 && effect->speed == 42) {
            return true;
        }
    }
    return false;
}

typedef struct {
    KiComboReplay *replay;
    KiSoundSink sink;
    void *context;
} ComboAudio;

static void replay_sound(void *context, const KiSoundEvent *event) {
    ComboAudio *audio = context;
    KiComboReplay *replay = audio->replay;
    if (audio->sink) {
        audio->sink(audio->context, event);
    }
    if (replay->watching && replay->challenge->kind == KI_COMBO_ULTRA && event->direct &&
        event->side == replay->challenge->seat && event->source == 0x8800b760 &&
        event->value == 5354) {
        replay->end = replay->tick + replay->voice_ticks + 1;
    }
}

unsigned ki_combo_practice_result(const KiGame *game, unsigned side, unsigned previous_timer,
                                  KiComboKind *kind) {
    const KiAnnouncerState *result = &game->combat.announcer;
    *kind = result->ultra_mode == 2 ? KI_COMBO_ULTRA : KI_COMBO_KILLER;
    return result->ultra_mode != 1 && result->timer[side] > previous_timer &&
                   result->count[side] < 99
               ? result->count[side]
               : 0;
}

bool ki_combo_replay_step(KiComboReplay *replay, KiGame *game, const uint8_t *effects,
                          KiTickInput live, KiSoundSink sink, void *context) {
    const KiComboTape *tape = current_tape(replay);
    const unsigned seat = replay->challenge->seat;
    const unsigned run = run_at(tape, replay->tick);
    KiTickInput input = {.tick = game->simulation.tick};
    if (replay->tick < tape->ticks) {
        input.held[0] = run_input(tape->runs[run], 0);
        input.held[1] = run_input(tape->runs[run], 1);
    }
    if (!replay->watching) {
        input.held[seat] = live.held[0];
        input.pressed[seat] = live.pressed[0];
        const uint16_t held = live.held[0] | (live.pressed[0] & 0x3f4);
        if (input_change(held, game->previous_held[seat]) || (live.pressed[0] & held)) {
            unsigned count = replay->history_count;
            if (count == KI_COMBO_INPUT_HISTORY) {
                memmove(replay->history, replay->history + 1, --count * sizeof *replay->history);
            }
            replay->history[count] = held;
            replay->history_count = count + 1;
            replay->guide = next_input(tape, replay->guide, seat);
            if (replay->guide < tape->count && run_input(tape->runs[replay->guide], seat) == held) {
                ++replay->guide;
            }
        }
    }
    const unsigned prior_timer = game->combat.announcer.timer[seat];
    ComboAudio audio = {replay, sink, context};
    if (!ki_game_step_sound(game, effects, &input, NULL, NULL, NULL, replay_sound, &audio)) {
        return false;
    }
    ki_game_arcade_clock_update_hud(game);
    ++replay->tick;

    if (replay->setup) {
        replay->flight = slow_fireball_in_flight(game) ? replay->flight + 1 : 0;
        if (replay->watching ? replay->tick == tape->ticks : replay->flight >= 120) {
            start_segment(game, replay->challenge);
            replay->setup = false;
            replay->tick = replay->guide = replay->history_count = 0;
        }
    } else {
        KiComboKind kind;
        unsigned hits = ki_combo_practice_result(game, seat, prior_timer, &kind);
        if (kind == replay->challenge->kind && hits >= replay->challenge->hits) {
            replay->result = true;
        }
        if (replay->watching && replay->tick >= tape->ticks + replay->voice_ticks && !replay->end) {
            replay->failed = !replay->result;
            replay->complete = replay->result;
        }
        if (replay->end && replay->tick >= replay->end) {
            replay->complete = replay->result;
            replay->failed = !replay->result;
        }
    }
    return true;
}

unsigned ki_combo_replay_inputs(const KiComboReplay *replay, uint16_t out[KI_COMBO_INPUT_HISTORY]) {
    const KiComboTape *tape = current_tape(replay);
    const unsigned seat = replay->challenge->seat;
    unsigned count = 0;
    if (replay->watching) {
        unsigned run = replay->tick ? run_at(tape, replay->tick - 1) + 1 : 0;
        while (run && count < KI_COMBO_INPUT_HISTORY) {
            --run;
            uint16_t held = run_input(tape->runs[run], seat);
            if (input_change(held, run ? run_input(tape->runs[run - 1], seat) : 0)) {
                out[KI_COMBO_INPUT_HISTORY - ++count] = held;
            }
        }
        memmove(out, out + KI_COMBO_INPUT_HISTORY - count, count * sizeof *out);
    } else {
        for (unsigned run = next_input(tape, replay->guide, seat);
             run < tape->count && count < KI_COMBO_INPUT_HISTORY;
             run = next_input(tape, run + 1, seat)) {
            out[count++] = run_input(tape->runs[run], seat);
        }
    }
    return count;
}

void ki_combo_input_label(uint16_t held, char out[24]) {
    static const char directions[] = "LRUD";
    static const char *const buttons[] = {"LP", "MP", "HP", "LK", "MK", "HK"};
    char *end = out;
    for (unsigned i = 0; i < 4; ++i) {
        if (held & (1u << i)) {
            *end++ = directions[i];
        }
    }
    for (unsigned i = 0; i < 6; ++i) {
        if (held & (16u << i)) {
            if (end != out) {
                *end++ = ' ';
            }
            *end++ = buttons[i][0];
            *end++ = buttons[i][1];
        }
    }
    *end = '\0';
}
