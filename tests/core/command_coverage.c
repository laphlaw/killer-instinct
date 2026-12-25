#include "core/combat/commands.c"
#include "controller_fixture.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    HISTORY_WORDS = 256,
    ACTIVE_LIMIT = 650,
    JUMP_PREVIEW = 8,
    NO_ACTION = 256,
    OPENER_LIMIT = 128,
    COMBO_WINDOW_LIMIT = 12,
    COMBO_HIT_LIMIT = 4,
    COMBO_MODES = 4,
    PREHOLD_STEP = 12,
    PREHOLD_TRIALS = 6,
    DEFAULT_VARIANTS = 3,
    WINDOW_OFFSETS = 10,
    SPINAL_BREAKER_TICKS = 64,
    SPINAL_SKULL_DELAY = 36
};

typedef enum { STANDING, CROUCHING, JUMPING } OpponentPosture;

static const struct {
    int distance;
    OpponentPosture posture;
} spacing_profiles[] = {
    {-1, STANDING},  {44, STANDING},  {84, STANDING}, {192, STANDING},
    {-1, CROUCHING}, {44, CROUCHING}, {-1, JUMPING},  {44, JUMPING},
};

typedef struct {
    uint32_t words[HISTORY_WORDS], assigned[HISTORY_WORDS];
    bool extended_combo;
} Witness;

typedef struct {
    unsigned count, distance_q8, life_q8;
    bool danger, depleted, interactive, supplemental;
    uint16_t held[HISTORY_WORDS], opponent_held[OPENER_LIMIT];
} Opener;

typedef struct {
    const Opener *inputs;
    const uint16_t *other_held;
    unsigned action, wait, jump_delay, rival_jump_tick;
    bool contact, opponent_attacks, require_breaker, recorded_spacing;
    unsigned combo_hits, combo_mode, opponent_life_q8, min_resource;
} OpenerTrial;

static Opener openers[KI_CHARACTER_COUNT][2][2][NO_ACTION];
static bool seed_resources, seed_contact, seed_combo;

typedef struct {
    const Opener *opener;
    unsigned action, profile;
    unsigned first[COMBO_HIT_LIMIT], last[COMBO_HIT_LIMIT];
    unsigned peak;
} ComboWindow;

static ComboWindow combo_windows[2][2][2][COMBO_WINDOW_LIMIT];
static ComboWindow qualified_windows[COMBO_MODES][2][2][COMBO_WINDOW_LIMIT];

typedef struct {
    unsigned count, trigger, selected, ticks, finisher_type, ultra_mode, result_owner;
    unsigned error[3];
    bool entered, exited, rejected_tick, without_edge;
    int32_t distance_q8;
    bool danger, depleted;
    OpponentPosture posture;
    bool opponent_airborne, opponent_crouching;
    unsigned opener, opener_wait, opener_jump_delay, opener_rival_jump;
    unsigned last_landed, last_selected, combo_hits;
    unsigned opponent_combo_hits, breaker_tick, resource_count, prehold_ticks;
    unsigned initial_resources, initial_last_landed;
    unsigned initial_combo_hits, initial_combo_stun_ticks, initial_combo_flags;
    unsigned initial_combo_held;
    bool opponent_opened;
    unsigned opponent_life_q8;
    uint16_t held[HISTORY_WORDS], opponent_held[HISTORY_WORDS];
} ControllerRun;

static bool write_bits(Witness *w, int cursor, uint32_t mask, uint32_t value) {
    if (cursor < 0 || ((w->words[cursor] ^ value) & mask & w->assigned[cursor])) {
        return false;
    }
    w->words[cursor] = (w->words[cursor] & ~mask) | (value & mask);
    w->assigned[cursor] |= mask;
    return true;
}

static bool write_window(Witness *w, int *cursor, unsigned window, unsigned want, unsigned mask,
                         unsigned skip) {
    for (unsigned offset = skip; offset < window && (int)offset <= *cursor; ++offset) {
        if (write_bits(w, *cursor - (int)offset, mask, want)) {
            *cursor -= (int)offset;
            return true;
        }
    }
    return false;
}

/* Construct a candidate state. The real predicate evaluator still decides
 * whether this particular context satisfies the recovered program. */
static void configure(KiCommandContext *c, const uint8_t *data, unsigned end) {
    int nearest = 0, farthest = 255;
    for (unsigned i = 0; i < end; i += 3) {
        unsigned a = data[i + 1], b = data[i + 2];
        switch (data[i]) {
        case 0xe0: {
            int limit = (int)cmd_radius[c->opponent.character] + (int)a - 1;
            if (limit < farthest) {
                farthest = limit;
            }
            break;
        }
        case 0xea: {
            int limit = (int)cmd_radius[c->opponent.character] + (int)a + 1;
            if (limit > nearest) {
                nearest = limit;
            }
            break;
        }
        case 0xe2:
            c->opponent.flags |= 16;
            if (c->self.hits < a) {
                c->self.hits = a;
            }
            break;
        case 0xe3:
            c->self.hit_action = a ? a : b;
            break;
        case 0xe4:
            c->opponent.flags |= 1;
            break;
        case 0xe5:
            if (c->self.charge_count < a) {
                c->self.charge_count = a;
            }
            break;
        case 0xe6:
            c->self.action = a ? a : b;
            break;
        case 0xe7:
            c->opponent.shadow_height_q8 = 0;
            break;
        case 0xe8:
            c->self.flags |= 16;
            if (c->opponent.hits < a) {
                c->opponent.hits = a;
            }
            break;
        case 0xe9:
            c->opponent.second_bar = 1;
            c->opponent.life_q8 = 0x1000;
            c->opponent.danger = 1;
            c->opponent.danger_ticks = 100;
            c->opponent.finish = 1;
            break;
        case 0xeb:
            c->opponent.shadow_height_q8 = 256;
            break;
        }
    }
    c->distance_q8 = (nearest <= farthest ? (nearest + farthest) / 2 : nearest) * 256;
}

static bool generate(Witness *w, const CmdGroup *group, const CmdProgram *program, int facing,
                     unsigned buttons, unsigned variant) {
    enum { LAST = HISTORY_WORDS - 1 };

    const uint8_t *data = cmd_bytes + program->offset;
    int cursor = LAST;
    unsigned window_offsets = variant < DEFAULT_VARIANTS ? 0 : variant - DEFAULT_VARIANTS;
    if (group->release) {
        if (!write_bits(w, LAST, buttons, 0)) {
            return false;
        }
        for (unsigned n = 0; n < group->hold; ++n) {
            if (!write_bits(w, LAST - 1 - (int)n, group->mask, group->mask)) {
                return false;
            }
        }
    } else {
        if (!write_bits(w, LAST, buttons, buttons)) {
            return false;
        }
        if (!write_bits(w, LAST - 1, buttons, 0)) {
            return false;
        }
    }
    for (unsigned i = program->length - 3; i;) {
        i -= 3;
        const unsigned op = data[i], a = data[i + 1], b = data[i + 2];
        unsigned want, mask;
        if (op == 0xe1) {
            const unsigned skip = variant < DEFAULT_VARIANTS ? (variant == 2 && a > 1)
                                                             : window_offsets % WINDOW_OFFSETS;
            window_offsets /= WINDOW_OFFSETS;
            if (!decode(b, facing, true, &want, &mask) ||
                !write_window(w, &cursor, a, want, mask, skip)) {
                return false;
            }
        } else if (op < 0xe0) {
            if (!decode(op, facing, false, &want, &mask)) {
                return false;
            }
            if (b == 255) {
                if (!want) {
                    return false;
                }
                const unsigned lowest = want & -want;
                if (!write_window(w, &cursor, a, lowest << 16, lowest << 16,
                                  variant == 2 && a > 1)) {
                    return false;
                }
                if (!write_bits(w, cursor, lowest, lowest)) {
                    return false;
                }
                if (cursor > 0 && !(w->assigned[cursor - 1] & lowest)) {
                    write_bits(w, cursor - 1, lowest, 0);
                }
                --cursor;
            } else {
                const unsigned count = variant == 1 && b > a ? b : a;
                for (unsigned n = 0; n < count; ++n) {
                    if (!write_bits(w, cursor--, mask, want)) {
                        return false;
                    }
                }
            }
        }
    }
    return true;
}

static bool matches(KiCommandResult result, const CmdProgram *program) {
    return !result.error && result.matched && result.candidate == program->address &&
           result.action == cmd_bytes[program->offset + program->length - 2];
}

static bool pad_release(Witness *w, unsigned buttons, unsigned ticks) {
    unsigned first = 0;
    while (first < HISTORY_WORDS - 1 && !w->assigned[first]) {
        ++first;
    }
    if (first < ticks) {
        return false;
    }
    unsigned held = w->words[first] & 63u;
    if (!(held & buttons)) {
        held |= buttons;
        /* A direction charge can start before the button hold required for
         * release. Carry the buttons through samples where they were free. */
        for (unsigned i = first; i < HISTORY_WORDS - 1; ++i) {
            const unsigned free_buttons = buttons & ~w->assigned[i];
            w->words[i] |= free_buttons;
            w->assigned[i] |= free_buttons;
        }
    }

    /* Let the normal attack started by the initial press finish before the
     * motion, while keeping the attack held for the final release edge. */
    for (unsigned i = first - ticks; i < first; ++i) {
        w->words[i] = held;
        w->assigned[i] = 63u;
    }
    return true;
}

static bool derived_dispatch(const Witness *w, KiCommandContext context,
                             const CmdProgram *program) {
    uint32_t derived[HISTORY_WORDS];
    unsigned previous = 0;
    for (unsigned i = 0; i < HISTORY_WORDS; ++i) {
        const unsigned held = w->words[i] & 1023;
        derived[i] = held | ((held & ~previous) << 16);
        previous = held;
    }
    const unsigned held = derived[HISTORY_WORDS - 1] & 1023;
    const unsigned prior = derived[HISTORY_WORDS - 2] & 1023;
    context.history = derived;
    context.pressed = (held & ~prior) & 63;
    context.released = (prior & ~held) & 63;
    return matches(ki_commands_select(&context), program);
}

static uint16_t controller_held(unsigned sample) {
    /* Command histories store Up/Down/Left/Right above the six attacks.
     * KiTickInput stores Left/Right/Up/Down below them. */
    return ((sample & 63) << 4) | ((sample >> 8) & 3) | ((sample >> 4) & 12);
}

static bool advance_controller(KiGame *game, const uint8_t *bank, unsigned player, uint16_t held,
                               uint16_t opponent_held, ControllerRun *run) {
    KiTickInput input = {.tick = game->simulation.tick};
    input.held[player] = held;
    input.held[1 - player] = opponent_held;
    if (!ki_game_step(game, bank, &input)) {
        run->rejected_tick = true;
        return false;
    }
    ++run->ticks;
    run->error[0] = game->combat.players[0].error;
    run->error[1] = game->combat.players[1].error;
    run->error[2] = game->effects.errors;
    if (game->combat.finishing.type) {
        run->finisher_type = game->combat.finishing.type;
    }
    if (game->combat.announcer.ultra_mode) {
        run->ultra_mode = game->combat.announcer.ultra_mode;
    }
    if (game->combat.finishing.result_owner) {
        run->result_owner = game->combat.finishing.result_owner;
    }
    if (!run->breaker_tick && game->combat.breaker_notice &&
        game->combat.announcer.count[player] == 99) {
        run->breaker_tick = run->ticks;
    }
    return !(run->error[0] || run->error[1] || run->error[2]);
}

static void check_controller_encoding(const uint8_t *bank) {
    static const unsigned horizontal[] = {0, 256, 512}, vertical[] = {0, 64, 128};
    for (unsigned h = 0; h < 3; ++h) {
        for (unsigned v = 0; v < 3; ++v) {
            for (unsigned attacks = 0; attacks < 64; ++attacks) {
                KiGame game;
                assert(ki_game_reset_characters(&game, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE));
                unsigned sample = horizontal[h] | vertical[v] | attacks;
                KiTickInput input = {.held = {controller_held(sample), controller_held(sample)}};
                assert(ki_game_step(&game, bank, &input));
                assert(game.combat.input.samples[0][0] == (sample | sample << 16));
                assert(game.combat.input.samples[1][0] == (sample | sample << 16));
            }
        }
    }
}

static KiCommandContext observed_combo(const KiGame *game, unsigned player) {
    const KiActorCommands *self = &game->combat.commands[player];
    const KiCombatState *victim = &game->combat.players[1 - player];
    return (KiCommandContext){
        .self = {.hits = self->hits, .links = self->links, .state_dc = self->state_dc},
        .opponent = {.flags = victim->active ? victim->flags : 0},
    };
}

static ControllerRun run_controller(const uint8_t *bank, const Witness *w, KiCommandContext context,
                                    unsigned fighter, unsigned opponent, unsigned action,
                                    bool depleted, unsigned profile, const OpenerTrial *opener) {
    const unsigned player = context.player;
    KiGame game;
    const Opener *inputs = opener ? opener->inputs : NULL;
    const bool recorded_setup =
        inputs && (inputs->danger || inputs->life_q8 || inputs->interactive);
    const unsigned starting_life = recorded_setup ? inputs->life_q8
                                   : opener       ? opener->opponent_life_q8
                                                  : 0;
    const int distance = spacing_profiles[profile].distance;
    const OpponentPosture posture = spacing_profiles[profile].posture;
    unsigned first = 0;
    while (first < HISTORY_WORDS - 1 && !w->assigned[first]) {
        ++first;
    }
    const unsigned jump = HISTORY_WORDS - 1 - JUMP_PREVIEW;
    if ((context.stance == 2 || posture != STANDING) && first > jump) {
        first = jump;
    }
    const unsigned trigger = HISTORY_WORDS - first;
    const unsigned combo_hits =
        seed_combo && !opener && (context.opponent.flags & 16u) ? context.self.hits : 0;
    KiControllerFixture fixture = {
        .fighter = fighter,
        .opponent = opponent,
        .player = player,
        .facing = context.facing,
        .distance_q8 = (recorded_setup || (opener && opener->recorded_spacing))
                           ? (int32_t)inputs->distance_q8
                       : distance < 0 ? context.distance_q8
                                      : distance * 256,
        .danger = recorded_setup ? inputs->danger : context.opponent.second_bar && !starting_life,
        .depleted = recorded_setup ? inputs->depleted : depleted && !starting_life,
        .opponent_life_q8 = starting_life,
        .initial_resources = seed_resources ? context.self.charge_count : 0,
        .initial_last_landed = seed_contact ? context.self.hit_action : 0,
        .combo_hits = combo_hits,
        .combo_stun_ticks = combo_hits ? trigger + 4 : 0,
        .combo_flags =
            combo_hits && w->extended_combo ? KI_FIXTURE_COMBO_AIRBORNE | KI_FIXTURE_COMBO_HIGH |
                                                  (trigger > 10 ? KI_FIXTURE_COMBO_CORNER : 0)
            : combo_hits ? (context.opponent.shadow_height_q8 > 0 ? KI_FIXTURE_COMBO_AIRBORNE : 0) |
                               (trigger > 32 ? KI_FIXTURE_COMBO_CORNER : 0)
                         : 0,
        .combo_initial_held =
            combo_hits && w->extended_combo ? controller_held(w->words[first]) & ~15u : 0};
    assert(ki_controller_fixture_setup(&game, fixture));

    ControllerRun run = {.trigger = trigger,
                         .selected = NO_ACTION,
                         .distance_q8 = fixture.distance_q8,
                         .posture = posture,
                         .danger = fixture.danger,
                         .opponent_life_q8 = starting_life,
                         .initial_resources = fixture.initial_resources,
                         .initial_last_landed = fixture.initial_last_landed,
                         .initial_combo_hits = fixture.combo_hits,
                         .initial_combo_stun_ticks = fixture.combo_stun_ticks,
                         .initial_combo_flags = fixture.combo_flags,
                         .initial_combo_held = fixture.combo_initial_held,
                         .depleted = fixture.depleted && fixture.danger,
                         .opener = NO_ACTION};
    const unsigned prefix = inputs ? inputs->count + opener->jump_delay : 0;
    if (opener && run.trigger + prefix + opener->wait > HISTORY_WORDS) {
        return (ControllerRun){0};
    }
    if (run.depleted && !advance_controller(&game, bank, player, 0, 0, &run)) {
        return run;
    }
    if (opener) {
        const unsigned opening_player = opener->opponent_attacks ? 1 - player : player;
        run.opener = opener->action;
        run.opponent_opened = opener->opponent_attacks;
        run.opener_wait = opener->wait;
        run.opener_jump_delay = opener->jump_delay;
        run.opener_rival_jump = opener->rival_jump_tick;
        run.trigger += prefix + opener->wait;
        const uint16_t *other_inputs = opener->other_held;
        if (inputs->interactive) {
            other_inputs = inputs->opponent_held;
        }
        for (unsigned n = 0; n < prefix + opener->wait; ++n) {
            unsigned held = 0;
            if (n == 0) {
                held = inputs->held[0];
            } else if (n > opener->jump_delay && n < prefix) {
                held = inputs->held[n - opener->jump_delay];
            }
            const unsigned self_held = opener->opponent_attacks ? 0 : held;
            unsigned other_held = opener->opponent_attacks            ? held
                                  : other_inputs && n < inputs->count ? other_inputs[n]
                                                                      : 0;
            if (n + 1 == opener->rival_jump_tick) {
                other_held |= 4;
            }
            run.opponent_held[run.count] = other_held;
            run.held[run.count++] = self_held;
            if (!advance_controller(&game, bank, player, self_held, other_held, &run)) {
                return run;
            }
            if (n + 1 == prefix && game.combat.players[opening_player].action != opener->action) {
                return run;
            }
        }
    }
    KiGame before_trigger;
    for (unsigned i = first; i < HISTORY_WORDS; ++i) {
        unsigned held = controller_held(w->words[i]);
        unsigned opponent_held = posture == CROUCHING ? 8 : posture == JUMPING && i == jump ? 4 : 0;
        if (context.stance == 2 && i == jump) {
            held |= 4;
        }
        if (context.stance == 1 && i == HISTORY_WORDS - 1) {
            held |= 8;
        }
        const unsigned prior = game.combat.commands[player].action_tick;
        if (i == HISTORY_WORDS - 1) {
            before_trigger = game;
            run.opponent_airborne = game.simulation.fighters[1 - player].airborne;
            run.opponent_crouching = game.simulation.fighters[1 - player].crouching;
            run.last_landed = game.combat.commands[player].hit_action;
            run.last_selected = game.combat.commands[player].action;
            run.combo_hits = game.combat.commands[player].hits;
            run.resource_count = game.combat.commands[player].charge_count;
            run.opponent_combo_hits =
                game.combat.commands[1 - player].hits + game.combat.commands[1 - player].links;
            if (opener) {
                if (opener->min_resource && (run.resource_count < opener->min_resource ||
                                             (opener->require_breaker && !run.breaker_tick))) {
                    return run;
                }
                if (opener->opponent_attacks) {
                    KiCommandContext attacking = observed_combo(&game, 1 - player);
                    KiCommandContext live = {.self = attacking.opponent,
                                             .opponent = attacking.self};
                    if (!predicate(&live, 0xe8, opener->combo_hits, opener->combo_mode)) {
                        return run;
                    }
                } else if (opener->combo_hits) {
                    KiCommandContext live = observed_combo(&game, player);
                    if (!predicate(&live, 0xe2, opener->combo_hits, opener->combo_mode)) {
                        return run;
                    }
                } else if (!opener->min_resource &&
                           (opener->contact ? run.last_landed : run.last_selected) !=
                               opener->action) {
                    return run;
                }
            }
        }
        const bool clean = advance_controller(&game, bank, player, held, opponent_held, &run);
        run.opponent_held[run.count] = opponent_held;
        run.held[run.count++] = held;
        if (i == HISTORY_WORDS - 1 && game.combat.commands[player].action_tick != prior) {
            run.selected = game.combat.players[player].action;
            run.entered = run.selected == action;
            if (run.entered) {
                /* Keep the same directions and omit the attack edge. A queued
                 * action can otherwise look like a controller dispatch here. */
                unsigned stable = (held & 15) | (before_trigger.previous_held[player] & ~15u);
                ControllerRun control = {0};
                (void)advance_controller(&before_trigger, bank, player, stable, opponent_held,
                                         &control);
                run.without_edge = before_trigger.combat.commands[player].action_tick != prior &&
                                   before_trigger.combat.players[player].action == action;
                run.entered = !run.without_edge;
            }
        }
        if (!clean) {
            return run;
        }
    }
    if (!run.entered) {
        return run;
    }
    for (unsigned i = 0; i <= ACTIVE_LIMIT; ++i) {
        if (game.combat.players[player].action != action || !game.combat.players[player].active) {
            run.exited = true;
        }
        if (i == ACTIVE_LIMIT || !advance_controller(&game, bank, player, 0, 0, &run)) {
            break;
        }
    }
    return run;
}

static unsigned controller_quality(const ControllerRun *run) {
    const bool clean = !(run->rejected_tick || run->error[0] || run->error[1] || run->error[2]);
    if (run->entered) {
        return clean ? (run->exited ? 5 : 4) : 3;
    }
    return clean ? (run->selected != NO_ACTION ? 2 : 1) : 0;
}

static void rank_combo_window(ComboWindow *windows, ComboWindow window) {
    for (unsigned i = 0; i < COMBO_WINDOW_LIMIT; ++i) {
        if (window.peak > windows[i].peak) {
            memmove(windows + i + 1, windows + i, (COMBO_WINDOW_LIMIT - i - 1) * sizeof window);
            windows[i] = window;
            return;
        }
    }
}

static void record_combo_tick(ComboWindow *window, unsigned hits, unsigned elapsed) {
    if (hits > window->peak) {
        window->peak = hits;
    }
    for (unsigned h = 0; h < hits && h < COMBO_HIT_LIMIT; ++h) {
        if (!window->first[h]) {
            window->first[h] = elapsed;
        }
        window->last[h] = elapsed;
    }
}

static void measure_combo_windows(const uint8_t *bank, unsigned fighter, unsigned opponent,
                                  ComboWindow windows[2][2][COMBO_WINDOW_LIMIT],
                                  bool qualify_modes) {
    for (unsigned player = 0; player < 2; ++player) {
        for (unsigned reverse = 0; reverse < 2; ++reverse) {
            for (unsigned action = 0; action < NO_ACTION; ++action) {
                const Opener *opener = &openers[fighter][player][reverse][action];
                if (!opener->count || opener->danger || opener->life_q8 || opener->interactive ||
                    (opener->supplemental && !qualify_modes)) {
                    continue;
                }
                for (unsigned profile = 1; profile <= 2; ++profile) {
                    KiGame game;
                    KiControllerFixture fixture = {
                        .fighter = fighter,
                        .opponent = opponent,
                        .player = player,
                        .facing = reverse ? -1 : 1,
                        .distance_q8 = spacing_profiles[profile].distance * 256,
                    };
                    assert(ki_controller_fixture_setup(&game, fixture));
                    ComboWindow window = {.opener = opener, .action = action, .profile = profile};
                    ComboWindow qualified[COMBO_MODES];
                    for (unsigned mode = 0; mode < COMBO_MODES; ++mode) {
                        qualified[mode] = window;
                    }
                    ControllerRun run = {0};
                    for (unsigned n = 0; n < opener->count + 72; ++n) {
                        unsigned held = n < opener->count ? opener->held[n] : 0;
                        if (!advance_controller(&game, bank, player, held, 0, &run)) {
                            break;
                        }
                        if (n + 1 < opener->count) {
                            continue;
                        }
                        if (n + 1 == opener->count &&
                            game.combat.players[player].action != action) {
                            break;
                        }
                        KiCommandContext live = observed_combo(&game, player);
                        if (!(live.opponent.flags & 16u)) {
                            continue;
                        }
                        const unsigned hits = live.self.hits + live.self.links;
                        const unsigned elapsed = n + 2 - opener->count;
                        if (!opener->supplemental) {
                            record_combo_tick(
                                &window, hits > COMBO_HIT_LIMIT ? COMBO_HIT_LIMIT : hits, elapsed);
                        }
                        if (qualify_modes) {
                            for (unsigned mode = 0; mode < COMBO_MODES; ++mode) {
                                if (predicate(&live, 0xe2, hits, mode)) {
                                    record_combo_tick(&qualified[mode], hits, elapsed);
                                }
                            }
                        }
                    }
                    if (qualify_modes) {
                        for (unsigned mode = 0; mode < COMBO_MODES; ++mode) {
                            if (qualified[mode].peak) {
                                rank_combo_window(qualified_windows[mode][player][reverse],
                                                  qualified[mode]);
                            }
                        }
                    }
                    if (window.peak) {
                        rank_combo_window(windows[player][reverse], window);
                    }
                }
            }
        }
    }
}

static void try_combo_window(ControllerRun *best, const uint8_t *bank, const Witness *w,
                             KiCommandContext context, unsigned fighter, unsigned opponent,
                             unsigned action, bool depleted, unsigned hits, unsigned mode,
                             unsigned starting_life, bool opponent_attacks) {
    if (!hits || hits > COMBO_HIT_LIMIT) {
        return;
    }
    const unsigned player = context.player ^ opponent_attacks;
    const unsigned reverse = (context.facing < 0) ^ opponent_attacks;
    unsigned first = 0;
    while (first < HISTORY_WORDS - 1 && !w->assigned[first]) {
        ++first;
    }
    if (context.stance == 2 && first > HISTORY_WORDS - 1 - JUMP_PREVIEW) {
        first = HISTORY_WORDS - 1 - JUMP_PREVIEW;
    }
    const unsigned preroll = HISTORY_WORDS - 1 - first;
    const unsigned sources = !opponent_attacks && mode < COMBO_MODES ? 2 : 1;
    for (unsigned source = 0; source < sources; ++source) {
        const ComboWindow *windows = source ? qualified_windows[mode][player][reverse]
                                            : combo_windows[opponent_attacks][player][reverse];
        for (unsigned i = 0; i < COMBO_WINDOW_LIMIT && windows[i].peak >= hits; ++i) {
            const ComboWindow *window = &windows[i];
            if (!opponent_attacks && window->action == action) {
                continue;
            }
            unsigned start =
                window->first[hits - 1] > preroll + 1 ? window->first[hits - 1] - preroll - 1 : 0;
            unsigned stop = window->last[hits - 1] > preroll ? window->last[hits - 1] - preroll : 1;
            for (unsigned wait = start; wait <= stop; ++wait) {
                OpenerTrial trial = {.inputs = window->opener,
                                     .action = window->action,
                                     .wait = wait,
                                     .combo_hits = hits,
                                     .combo_mode = mode,
                                     .opponent_life_q8 = starting_life,
                                     .opponent_attacks = opponent_attacks};
                ControllerRun run = run_controller(bank, w, context, fighter, opponent, action,
                                                   depleted, window->profile, &trial);
                if (run.trigger && controller_quality(&run) > controller_quality(best)) {
                    *best = run;
                }
                if (controller_quality(best) == 5) {
                    return;
                }
            }
        }
    }
}

static void spinal_breaker_controls(Opener *opener, uint16_t *other_held) {
    opener->count = SPINAL_BREAKER_TICKS;
    opener->held[61] = 2;
    opener->held[63] = 18;
    other_held[30] = 129;
    other_held[60] = 32;
    for (unsigned i = 0; i < 30; ++i) {
        other_held[i] = 2;
    }
}

static ControllerRun try_spinal_resource(const uint8_t *bank, const Witness *w,
                                         KiCommandContext context, unsigned action) {
    enum { SPACING = 1 };

    Opener opener = {0};
    uint16_t other_held[HISTORY_WORDS] = {0};
    spinal_breaker_controls(&opener, other_held);
    OpenerTrial trial = {.inputs = &opener,
                         .other_held = other_held,
                         .action = 92,
                         .wait = SPINAL_SKULL_DELAY,
                         .min_resource = 1,
                         .require_breaker = true};
    if (action == 105 || action == 106) {
        enum { RECOVERY = 28, APPROACH = 65 };

        static const uint16_t special[] = {2, 0, 66, 0, 0, 0, 0, 0};
        static const uint16_t combo[29] = {[0] = 2, [2] = 34, [12] = 256};
        const unsigned start = opener.count + SPINAL_SKULL_DELAY + RECOVERY;
        for (unsigned i = start; i < start + APPROACH; ++i) {
            opener.held[i] = 2;
        }
        opener.count = start + APPROACH;
        if (action == 105) {
            memcpy(opener.held + opener.count, special, sizeof special);
            opener.count += sizeof special / sizeof *special;
            trial.action = 65;
        } else {
            memcpy(opener.held + opener.count, combo, sizeof combo);
            opener.count += sizeof combo / sizeof *combo;
            trial.action = 22;
            trial.combo_hits = 2;
            trial.combo_mode = 1;
        }
        trial.wait = 0;
    }
    return run_controller(bank, w, context, KI_CHARACTER_SPINAL, KI_CHARACTER_SABREWULF, action,
                          false, SPACING, &trial);
}

static ControllerRun try_spinal_absorption(const uint8_t *bank, const Witness *w,
                                           KiCommandContext context, unsigned action) {
    enum { THIRD_ABSORB_TICK = 161, SHIELD_RECOVERY = 24, VOLLEY_INTERVAL = 64, SPACING = 1 };

    static const uint16_t volley[] = {2, 0, 2, 8, 9, 17};
    Opener opener = {.count = THIRD_ABSORB_TICK};
    uint16_t other_held[THIRD_ABSORB_TICK];
    for (unsigned tick = 0; tick < THIRD_ABSORB_TICK; ++tick) {
        opener.held[tick] = 17;
        const unsigned input = tick % VOLLEY_INTERVAL;
        other_held[tick] = input < sizeof volley / sizeof *volley ? volley[input] : 0;
    }
    OpenerTrial trial = {.inputs = &opener,
                         .other_held = other_held,
                         .action = 54,
                         .wait = SHIELD_RECOVERY,
                         .min_resource = 3};
    return run_controller(bank, w, context, KI_CHARACTER_SPINAL, KI_CHARACTER_FULGORE, action,
                          false, SPACING, &trial);
}

static void try_aerial_contact(ControllerRun *best, const uint8_t *bank, const Witness *w,
                               KiCommandContext context, unsigned fighter, unsigned opponent,
                               unsigned action, bool depleted, OpenerTrial trial) {
    static const unsigned rival_jumps[] = {0, 1, 5, 9, 13};
    /* Change when the opener lands and whether it connects with an airborne rival. */
    for (unsigned delay = 0; delay <= 16; delay += 8) {
        trial.jump_delay = delay;
        const unsigned first_jump = delay ? 0 : 1; /* The ordinary trials used (0, 0). */
        for (unsigned i = first_jump; i < sizeof rival_jumps / sizeof *rival_jumps; ++i) {
            trial.rival_jump_tick = rival_jumps[i];
            for (unsigned profile = 1; profile <= 2; ++profile) {
                for (unsigned wait = 0; wait <= 36; ++wait) {
                    trial.wait = wait;
                    ControllerRun run = run_controller(bank, w, context, fighter, opponent, action,
                                                       depleted, profile, &trial);
                    if (run.trigger && controller_quality(&run) > controller_quality(best)) {
                        *best = run;
                    }
                    if (controller_quality(best) == 5) {
                        return;
                    }
                }
            }
        }
    }
}

static void try_openers(ControllerRun *best, const uint8_t *bank, const Witness *w,
                        KiCommandContext context, unsigned fighter, unsigned opponent,
                        const CmdProgram *program, bool depleted) {
    const uint8_t *data = cmd_bytes + program->offset;
    const unsigned action = data[program->length - 2];
    unsigned starting_life = 0;
    for (unsigned i = 0; i < program->length - 3; i += 3) {
        if (data[i] == 0xe9 && (data[i + 1] == 0 || data[i + 1] == 3)) {
            starting_life = 0x3800;
        }
    }
    for (unsigned i = 0; i < program->length - 3; i += 3) {
        const unsigned op = data[i], first = data[i + 1], second = data[i + 2];
        if (op == 0xe5 && first == 1 && fighter == KI_CHARACTER_SPINAL &&
            opponent == KI_CHARACTER_SABREWULF && !context.player && context.facing == 1 &&
            !context.opponent.second_bar) {
            ControllerRun run = try_spinal_resource(bank, w, context, action);
            if (run.trigger && controller_quality(&run) > controller_quality(best)) {
                *best = run;
            }
            if (controller_quality(best) == 5) {
                return;
            }
        }
        if (op == 0xe5 && first == 3 && fighter == KI_CHARACTER_SPINAL &&
            opponent == KI_CHARACTER_FULGORE && !context.player && context.facing == 1 &&
            !context.opponent.second_bar) {
            ControllerRun run = try_spinal_absorption(bank, w, context, action);
            if (run.trigger && controller_quality(&run) > controller_quality(best)) {
                *best = run;
            }
            if (controller_quality(best) == 5) {
                return;
            }
        }
        if (op == 0xe2 || op == 0xe8) {
            try_combo_window(best, bank, w, context, fighter, opponent, action, depleted, first,
                             second, starting_life, op == 0xe8);
            if (controller_quality(best) == 5) {
                return;
            }
        }
        if (op != 0xe3 && op != 0xe6) {
            continue;
        }
        for (unsigned j = 0; j < 2; ++j) {
            const unsigned preceding = j ? second : first;
            if (!preceding || preceding == action || (j && second == first)) {
                continue;
            }
            const Opener *inputs = &openers[fighter][context.player][context.facing < 0][preceding];
            if (!inputs->count) {
                continue;
            }
            const bool recorded_setup = inputs->danger || inputs->life_q8 || inputs->interactive;
            const unsigned wait_limit = recorded_setup ? 203 : 54;
            const unsigned spacing_count = recorded_setup ? 1 : 2;
            for (unsigned wait = 0; wait <= wait_limit; ++wait) {
                for (unsigned profile = 1; profile <= spacing_count; ++profile) {
                    OpenerTrial trial = {
                        .inputs = inputs, .action = preceding, .wait = wait, .contact = op == 0xe3};
                    ControllerRun run = run_controller(bank, w, context, fighter, opponent, action,
                                                       depleted, profile, &trial);
                    if (run.trigger && controller_quality(&run) > controller_quality(best)) {
                        *best = run;
                    }
                    if (controller_quality(best) == 5) {
                        return;
                    }
                }
            }
            if (!recorded_setup && inputs->distance_q8 != 44 * 256 &&
                inputs->distance_q8 != 84 * 256) {
                for (unsigned wait = 0; wait <= wait_limit; ++wait) {
                    OpenerTrial trial = {.inputs = inputs,
                                         .action = preceding,
                                         .wait = wait,
                                         .contact = op == 0xe3,
                                         .recorded_spacing = true};
                    ControllerRun run = run_controller(bank, w, context, fighter, opponent, action,
                                                       depleted, 1, &trial);
                    if (run.trigger && controller_quality(&run) > controller_quality(best)) {
                        *best = run;
                    }
                    if (controller_quality(best) == 5) {
                        return;
                    }
                }
            }
            if (op == 0xe3 && !recorded_setup && (inputs->held[0] & 4u)) {
                OpenerTrial trial = {.inputs = inputs, .action = preceding, .contact = true};
                try_aerial_contact(best, bank, w, context, fighter, opponent, action, depleted,
                                   trial);
                if (controller_quality(best) == 5) {
                    return;
                }
            }
        }
    }
}

static void exercise(unsigned fighter, unsigned stance, unsigned group_index, unsigned candidate,
                     unsigned player, int facing, const uint8_t *bank, unsigned opponent,
                     bool depleted, unsigned profiles, bool use_openers) {
    const CmdGroup *group = &cmd_groups[group_index];
    const CmdProgram *program = &cmd_programs[cmd_candidates[candidate]];
    const char *outcome = "null_slot";
    ControllerRun best = {0};
    if (program->address) {
        outcome = "no_witness";
        unsigned level = 0;
        unsigned direction_windows = 0;
        for (unsigned offset = 0; offset < program->length - 3; offset += 3) {
            if (cmd_bytes[program->offset + offset] == 0xe1) {
                ++direction_windows;
            }
        }
        // Long overlapping motion windows can otherwise be read as a shorter move.
        const unsigned variants =
            DEFAULT_VARIANTS +
            (direction_windows >= 2 && program->length >= 30 ? WINDOW_OFFSETS * WINDOW_OFFSETS : 0);
        const unsigned ordinary_trials = profiles + use_openers;
        const unsigned trials =
            ordinary_trials + (bank && group->release ? PREHOLD_TRIALS * profiles : 0);
        for (unsigned trial = 0; trial < trials && controller_quality(&best) != 5; ++trial) {
            const unsigned prehold =
                trial < ordinary_trials ? 0
                                        : PREHOLD_STEP * (1 + (trial - ordinary_trials) / profiles);
            const unsigned profile = prehold ? (trial - ordinary_trials) % profiles : trial;
            for (unsigned variant = 0; variant < variants && (bank || level < 3); ++variant) {
                for (unsigned attempt = 0; attempt < 2 && (bank || level < 3); ++attempt) {
                    const unsigned buttons = attempt ? group->mask : group->mask & -group->mask;
                    if (attempt && !(group->mask & (group->mask - 1))) {
                        continue;
                    }
                    Witness witness = {0};
                    if (!generate(&witness, group, program, facing, buttons, variant)) {
                        continue;
                    }
                    if (prehold && !pad_release(&witness, group->mask, prehold)) {
                        continue;
                    }
                    KiCommandContext context = {
                        .history = witness.words,
                        .player = player,
                        .stance = stance,
                        .facing = facing,
                        .self = {.character = cmd_characters[fighter], .life_q8 = 0x7800},
                        .opponent = {.character = fighter == 0 ? 8 : 2, .life_q8 = 0x7800},
                        .permission_mask = 63,
                        .command_mask = 63,
                        .pressed = group->release ? 0 : buttons,
                        .released = group->release ? buttons : 0,
                    };
                    configure(&context, cmd_bytes + program->offset, program->length - 3);
                    if (derived_dispatch(&witness, context, program)) {
                        outcome = "held_history_dispatch";
                        level = 3;
                        if (bank && controller_quality(&best) != 5) {
                            const unsigned action =
                                cmd_bytes[program->offset + program->length - 2];
                            KiCommandContext actual = context;
                            actual.opponent.character = cmd_characters[opponent];
                            configure(&actual, cmd_bytes + program->offset, program->length - 3);
                            if (profile == profiles) {
                                try_openers(&best, bank, &witness, actual, fighter, opponent,
                                            program, depleted);
                                continue;
                            }
                            if (actual.opponent.second_bar &&
                                spacing_profiles[profile].posture != STANDING) {
                                continue;
                            }
                            ControllerRun run =
                                run_controller(bank, &witness, actual, fighter, opponent, action,
                                               depleted, profile, NULL);
                            if (seed_combo && (actual.opponent.flags & 16u) &&
                                controller_quality(&run) != 5 &&
                                (group->release || actual.opponent.shadow_height_q8 > 0)) {
                                witness.extended_combo = true;
                                ControllerRun alternate =
                                    run_controller(bank, &witness, actual, fighter, opponent,
                                                   action, depleted, profile, NULL);
                                if (controller_quality(&alternate) > controller_quality(&run)) {
                                    run = alternate;
                                }
                            }
                            if (action == 0 && stance == 1 && run.without_edge) {
                                /* Settle the crouch before checking whether the attack
                                 * edge selects action zero independently of crouch entry. */
                                if (write_bits(&witness, HISTORY_WORDS - 2, 128, 128)) {
                                    run = run_controller(bank, &witness, actual, fighter, opponent,
                                                         action, depleted, profile, NULL);
                                }
                            }
                            run.prehold_ticks = prehold;
                            if (!best.trigger ||
                                controller_quality(&run) > controller_quality(&best)) {
                                best = run;
                            }
                        }
                    } else if (level < 2 && matches(ki_commands_select(&context), program)) {
                        outcome = "synthetic_dispatch";
                        level = 2;
                    } else if (level == 0 &&
                               matches(ki_commands_test(&context, program->address), program)) {
                        outcome = "recognized_candidate";
                        level = 1;
                    }
                }
            }
        }
    }
    printf("%u,%u,%u,%u,%u,%d,%08x,%s", fighter, stance, group_index, candidate, player, facing,
           program->address, outcome);
    if (best.trigger) {
        printf(",%u,%u,%u,%u,%u,%u,%u,%u,%u,%08x,%08x,%u,%d,%u,%u,%u,%u,%u,%u,%u,%u,"
               "%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,",
               best.trigger, best.selected, best.ticks, best.entered, best.exited,
               best.finisher_type, best.ultra_mode, best.result_owner, controller_quality(&best),
               best.error[0], best.error[1], best.error[2], best.distance_q8, best.danger,
               best.rejected_tick, best.without_edge, opponent, best.depleted, best.posture,
               best.opponent_airborne, best.opponent_crouching, best.opener, best.opener_wait,
               best.opener_jump_delay, best.opener_rival_jump, best.last_landed, best.last_selected,
               best.combo_hits, best.opponent_life_q8, best.opponent_opened,
               best.opponent_combo_hits, best.breaker_tick, best.resource_count, best.prehold_ticks,
               best.initial_resources, best.initial_last_landed, best.initial_combo_hits,
               best.initial_combo_stun_ticks, best.initial_combo_flags, best.initial_combo_held);
        for (unsigned i = 0; i < best.count; ++i) {
            printf("%03x%03x", best.held[i], best.opponent_held[i]);
        }
    }
    putchar('\n');
}

static void read_openers(const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    unsigned fighter, player, reverse, action, count, distance, danger, depleted, life, flags;
    int fields;
    while ((fields = fscanf(file, "%u %u %u %u %u %u %u %u %u %u", &fighter, &player, &reverse,
                            &action, &count, &distance, &danger, &depleted, &life, &flags)) !=
           EOF) {
        assert(fields == 10 && fighter < KI_CHARACTER_COUNT && player < 2 && reverse < 2 &&
               action < NO_ACTION && count && count <= OPENER_LIMIT && distance <= 255 * 256 &&
               danger <= 1 && depleted <= danger && life <= 0x7800 && flags <= 3);
        Opener *opener = &openers[fighter][player][reverse][action];
        assert(!opener->count);
        opener->count = count;
        opener->interactive = (flags & 1u) != 0;
        opener->supplemental = (flags & 2u) != 0;
        opener->distance_q8 = distance;
        opener->life_q8 = life;
        opener->danger = danger;
        opener->depleted = depleted;
        for (unsigned i = 0; i < count; ++i) {
            unsigned word;
            assert(fscanf(file, "%u", &word) == 1 && word < 1024);
            opener->held[i] = word;
        }
        for (unsigned i = 0; opener->interactive && i < count; ++i) {
            unsigned word;
            assert(fscanf(file, "%u", &word) == 1 && word < 1024);
            opener->opponent_held[i] = word;
        }
    }
    assert(!ferror(file) && !fclose(file));
}

int main(int argc, char **argv) {
    uint8_t effects[KI_FX_BYTES];
    if (argc > 1 && !strcmp(argv[argc - 1], "--seed-combo")) {
        seed_combo = true;
        --argc;
        assert(argc >= 5);
    }
    if (argc > 1 && !strcmp(argv[argc - 1], "--seed-contact")) {
        seed_contact = true;
        --argc;
        assert(argc >= 5);
    }
    if (argc > 1 && !strcmp(argv[argc - 1], "--seed-resources")) {
        seed_resources = true;
        --argc;
        assert(argc >= 5);
    }
    assert(argc == 1 || argc == 5 || argc == 6 || argc == 7);
    unsigned opponent = KI_CHARACTER_COUNT, profiles = 1;
    bool depleted = false;
    if (argc >= 5) {
        FILE *input = fopen(argv[1], "rb");
        assert(input && fread(effects, 1, sizeof effects, input) == sizeof effects);
        assert(fgetc(input) == EOF && !fclose(input));
        opponent = (unsigned)strtoul(argv[2], NULL, 10);
        assert(opponent <= KI_CHARACTER_COUNT);
        assert(!seed_combo || opponent == KI_CHARACTER_SABREWULF);
        depleted = argv[3][0] == '1';
        if (argv[4][0] == '1') {
            profiles = sizeof spacing_profiles / sizeof *spacing_profiles;
        }
        if (argc >= 6) {
            read_openers(argv[5]);
        }
        check_controller_encoding(effects);
    }
    const uint8_t *bank = argc >= 5 ? effects : NULL;
    for (unsigned f = 0; f < sizeof cmd_characters / sizeof *cmd_characters; ++f) {
        unsigned rival = opponent < KI_CHARACTER_COUNT ? opponent
                         : f == KI_CHARACTER_COMBO     ? KI_CHARACTER_SABREWULF
                                                       : KI_CHARACTER_COMBO;
        if (argc == 7 && argv[6][0] == '1') {
            memset(combo_windows, 0, sizeof combo_windows);
            memset(qualified_windows, 0, sizeof qualified_windows);
            measure_combo_windows(bank, f, rival, combo_windows[0], true);
            measure_combo_windows(bank, rival, f, combo_windows[1], false);
        }
        for (unsigned stance = 0; stance < 3; ++stance) {
            const CmdTable *table = &cmd_tables[f][stance];
            for (unsigned g = table->first; g < table->first + table->count; ++g) {
                const CmdGroup *group = &cmd_groups[g];
                assert(group->mask && group->hold < HISTORY_WORDS);
                for (unsigned p = group->first; p < group->first + group->count; ++p) {
                    const CmdProgram *program = &cmd_programs[cmd_candidates[p]];
                    assert(!program->address || (program->length >= 3 && program->length % 3 == 0));
                    for (unsigned player = 0; player < 2; ++player) {
                        exercise(f, stance, g, p, player, 1, bank, rival, depleted, profiles,
                                 argc >= 6);
                        exercise(f, stance, g, p, player, -1, bank, rival, depleted, profiles,
                                 argc >= 6);
                    }
                }
            }
        }
    }
}
