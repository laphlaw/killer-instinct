/* Explicit reached matcher/dispatch contexts. Raw20180 is a retained natural
 * publication; these chosen Sabre histories are conditioned source cases,
 * never a claim about that natural action or an outer motion/AI caller. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static KiCombatHooks hooks(KiGame *g) {
    return (KiCombatHooks){.effects = &g->effects};
}

static void initialize(KiGame *g, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    g->simulation.separation_distance_q8 = 25600;
    g->simulation.fighters[p].action_mask = 0xffff;
    g->simulation.fighters[p].command_mask = 0xa55a;
    g->simulation.fighters[p].facing = p ? -1 : 1;
    g->combat.input.cursor = 19;
    g->combat.input.count = 256;
    g->combat.commands[p].selection_ff = 0xb0;
    g->combat.ai_actors[p].hint.category = 13;
    g->cpu_ai_state.reserved[8] = 199;
    g->cpu_ai_output[13] = 253;
}

static KiCommandResult select_raw(KiGame *g, unsigned p, uint16_t mode, uint8_t finish) {
    KiCombatHooks h = hooks(g);
    return ki_combat_select_command_raw_state(&g->combat, &h, &g->simulation, p, 0, mode, finish,
                                              0xbeef);
}

static void same_wire(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void raw_input_unchanged(const KiGame *before, const KiGame *after) {
    assert(!memcmp(&before->combat.input, &after->combat.input, sizeof before->combat.input));
    assert(!memcmp(&before->cpu_ai_state, &after->cpu_ai_state, sizeof before->cpu_ai_state));
    assert(!memcmp(before->cpu_ai_output, after->cpu_ai_output, sizeof before->cpu_ai_output));
    assert(!memcmp(&before->effects, &after->effects, sizeof before->effects));
    assert(before->simulation.tick == after->simulation.tick);
}

/* Original raw descriptors:33ae0[8] action2/9/40, reused extractor
 * source root; command programs70237/70270/7023a. No VM advancement. */
static void assert_dispatch(const KiGame *g, unsigned p, KiCommandResult r, uint32_t candidate,
                            unsigned action, uint32_t script, unsigned group, unsigned flags,
                            unsigned combo) {
    const KiCombatState *state = &g->combat.players[p];
    if (r.error || !r.matched || r.candidate != candidate || r.action != (int)action) {
        fprintf(stderr, "dispatch slot%u expected %08x/%u actual %08x/%d error%u matched%d\n", p,
                candidate, action, r.candidate, r.action, r.error, r.matched);
    }
    assert(!r.error && r.matched && r.candidate == candidate && r.action == (int)action);
    assert(state->active == 1 && state->action == action && state->script == script);
    assert(state->group == group && state->flags == flags && !state->error);
    assert(g->combat.commands[p].action == action);
    assert(g->combat.commands[p].combo == combo);
    assert(g->combat.commands[1 - p].received_metadata == r.metadata);
    assert(g->simulation.fighters[p].combat_lock && g->simulation.fighters[p].action_visual);
    assert(!g->simulation.fighters[p].action_mask && !g->simulation.fighters[p].command_mask);
    assert(!g->combat.cancels[p].mask && !g->combat.cancels[p].pressed);
}

static void ordinary(unsigned p) {
    KiGame g, old;
    for (unsigned kind = 0; kind < 3; ++kind) {
        initialize(&g, p);
        uint32_t raw = kind == 0 ? 0x00020180u : kind == 1 ? 0x00020000u : 0xfffe8180u;
        g.combat.input.held[p] = (uint16_t)raw;
        g.combat.input.pressed[p] = (uint16_t)(raw >> 16);
        g.combat.input.released[p] = 0xa55a;
        for (unsigned i = 0; i < 256; ++i) {
            g.combat.input.samples[p][i] = raw;
        }
        g.simulation.fighters[p].action_mask = 2;
        g.combat.cancels[p].mask = 0x214;
        g.combat.cancels[p].pressed = 0x10;
        memcpy(&old, &g, sizeof g);
        KiCommandResult r = select_raw(&g, p, 0, 0);
        /* kind2 has multiple attack presses: only MP is permitted explicitly. */
        assert_dispatch(&g, p, r, 0x88070237u, 2, 0x8806b2f8u, 4, 4, 2);
        assert(r.metadata == 0 && r.release == 0 && g.combat.commands[p].selection_ff == 0xb0);
        assert(g.combat.commands[p].action_tick == 0xbeef);
        raw_input_unchanged(&old, &g);
        /* Repeated raw presses remain a second attempt; no new edge is needed.
         * Admission is supplied explicitly again at this reached boundary. */
        g.simulation.fighters[p].action_mask = 2;
        r = select_raw(&g, p, 0, 0);
        assert_dispatch(&g, p, r, 0x88070237u, 2, 0x8806b2f8u, 4, 4, 2);
        raw_input_unchanged(&old, &g);
    }
    initialize(&g, p);
    g.simulation.separation_distance_q8 = 10000;
    g.combat.input.pressed[p] = 2;
    memcpy(&old, &g, sizeof g);
    KiCommandResult r = select_raw(&g, p, 0xffff, 255);
    assert_dispatch(&g, p, r, 0x8807023au, 40, 0x8806ce20u, 72, 4, 2);
    raw_input_unchanged(&old, &g);
    initialize(&g, p);
    g.combat.input.pressed[p] = 2;
    g.combat.input.held[p] = 0x180;
    for (unsigned i = 0; i < 256; ++i) {
        g.combat.input.samples[p][i] = 0x20180;
    }
    KiCombatHooks h = hooks(&g);
    memcpy(&old, &g, sizeof g);
    r = ki_combat_select_command_raw_state(&g.combat, &h, &g.simulation, p, 1, 0, 0, 0xbeef);
    assert_dispatch(&g, p, r, 0x88070270u, 9, 0x8806bde0u, 36, 5, 2);
    raw_input_unchanged(&old, &g);
}

static void release_flags(unsigned p) {
    KiGame g, old;
    for (unsigned flags = 0; flags <= 4; flags += 4) {
        initialize(&g, p);
        g.simulation.fighters[p].facing = 1;
        g.combat.players[p].flags = flags;
        g.combat.input.pressed[p] = 0;
        g.combat.input.released[p] = 2;
        g.combat.input.held[p] = 0x202;
        /* Source703cf: >=20 Back held samples, final Forward, MP held occurrence
         * within10 samples in its LOW held bits, and six MP-held samples before latest. */
        for (unsigned i = 0; i < 256; ++i) {
            g.combat.input.samples[p][i] = 0x102;
        }
        g.combat.input.samples[p][18] = 0x202;
        g.combat.input.samples[p][17] = 0x20102;
        memcpy(&old, &g, sizeof g);
        KiCommandResult r = select_raw(&g, p, 0, 0);
        assert(!r.error && r.matched && r.candidate == 0x880703cfu && r.release == 1);
        if (flags) {
            assert(r.action == -1 && g.combat.commands[p].pending == 31);
            assert(!g.combat.commands[p].pending_metadata);
            old.combat.commands[p].pending = 31;
            assert(!memcmp(&old, &g, sizeof g));
        } else {
            assert_dispatch(&g, p, r, 0x880703cfu, 31, 0x8806c602u, 67, 6, 3);
            assert(g.combat.commands[p].selection_ff == 0xb1);
            raw_input_unchanged(&old, &g);
        }
    }
}

static void canonical_mode(unsigned p) {
    KiGame g, old;
    for (unsigned kind = 0; kind < 3; ++kind) {
        initialize(&g, p);
        g.simulation.fighters[p].facing = 1;
        g.combat.players[1 - p].flags = kind == 2 ? 0 : 16;
        g.combat.commands[p].hits = 2;
        g.combat.vitals[1 - p].second_bar = 1;
        g.combat.vitals[1 - p].life_q8 = 0x2000;
        g.combat.input.pressed[p] = 8;
        g.combat.input.held[p] = 0x100;
        for (unsigned i = 0; i < 256; ++i) {
            g.combat.input.samples[p][i] = 0x200;
        }
        g.combat.input.samples[p][18] = 0x80100;
        g.combat.announcer.ultra_mode = kind ? 0 : 2;
        memcpy(&old, &g, sizeof g);
        KiCommandResult r = select_raw(&g, p, kind == 1 ? 0x100 : 0, 0);
        assert(!r.error && r.matched);
        if (!kind) {
            assert_dispatch(&g, p, r, 0x88070789u, 65, 0x8806e942u, 22, 6, 3);
            assert(r.metadata == 16 && g.combat.commands[1 - p].received_metadata == 16);
        } else {
            assert(r.candidate == 0x88070264u && r.action == 6 && r.metadata == 0);
        }
        raw_input_unchanged(&old, &g);
        assert(g.combat.announcer.ultra_mode == old.combat.announcer.ultra_mode);
    }
}

static void finish_predicate(unsigned p) {
    for (unsigned finish = 0; finish < 2; ++finish) {
        KiGame g, old;
        initialize(&g, p);
        g.simulation.fighters[p].facing = 1;
        g.simulation.separation_distance_q8 = 10000;
        g.combat.input.held[p] = 0x100;
        g.combat.input.pressed[p] = 16;
        g.combat.input.samples[p][18] = 0x100;
        g.combat.input.samples[p][16] = 0x100;
        g.combat.vitals[1 - p].danger = 43;
        g.combat.vitals[1 - p].danger_ticks = 100;
        g.combat.vitals[1 - p].second_bar = 1;
        g.combat.vitals[1 - p].life_q8 = 0x2000;
        g.combat.commands[1 - p].finish = 1;
        g.combat.announcer.ultra_mode = 2;
        memcpy(&old, &g, sizeof g);
        KiCommandResult r = select_raw(&g, p, 0x100, (uint8_t)finish);
        if (!finish) {
            assert_dispatch(&g, p, r, 0x880706ffu, 71, 0x8806e74au, 163, 4, 6);
        } else {
            assert(!r.error && r.matched && r.candidate != 0x880706ffu && r.action != 71);
        }
        raw_input_unchanged(&old, &g);
        assert(g.combat.announcer.ultra_mode == 2);
    }
}

typedef struct {
    KiGame *game;
    KiGame before;
    unsigned player, calls;
} Order;

static void order_observer(void *context, unsigned player, unsigned order) {
    Order *o = context;
    assert(player == o->player && order == 1 && !o->calls);
    ++o->calls;
    KiGame *g = o->game;
    o->before.combat.commands[1 - player].received_metadata = 0;
    /* Metadata is published first; action setup/F6/masks/guards/cancels have
     * not changed yet at the source painter callback. */
    assert(!memcmp(g, &o->before, sizeof *g));
}

static void observed_dispatch(unsigned p) {
    KiGame g;
    initialize(&g, p);
    g.simulation.tick = 65530;
    g.combat.input.pressed[p] = 2;
    g.combat.players[p].action = 7;
    g.combat.players[p].flags = 4;
    g.combat.commands[p].action = 11;
    g.combat.commands[p].pending = 17;
    g.combat.commands[p].action_tick = 123;
    g.combat.commands[1 - p].received_metadata = 99;
    g.combat.cancels[p].mask = 123;
    g.combat.cancels[p].pressed = 17;
    g.combat.guards[p].active = 1;
    g.combat.guards[p].block_script = 0x8806b200;
    Order o = {.game = &g, .player = p};
    memcpy(&o.before, &g, sizeof g);
    KiCombatHooks h = hooks(&g);
    h.context = &o;
    h.order = order_observer;
    KiCommandResult r =
        ki_combat_select_command_raw_state(&g.combat, &h, &g.simulation, p, 0, 0, 0, 0xffff);
    assert(o.calls == 1);
    assert_dispatch(&g, p, r, 0x88070237u, 2, 0x8806b2f8u, 4, 4, 2);
    assert(g.combat.commands[p].action_tick == 0xffff);
    assert(!g.combat.commands[p].pending && !g.combat.guards[p].active);
}

static void retained(unsigned p) {
    KiGame a, b, other, untouched;
    initialize(&a, p);
    initialize(&other, 1 - p);
    a.combat.input.held[p] = 0x180;
    a.combat.input.pressed[p] = 2;
    a.combat.input.samples[p][18] = 0x20180;
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&a, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&b, wire, n));
    memcpy(&untouched, &other, sizeof other);
    KiCommandResult x = select_raw(&a, p, 0, 0);
    (void)select_raw(&other, 1 - p, 0x100, 0);
    KiCommandResult y = select_raw(&b, p, 0, 0);
    assert(x.action == y.action && x.candidate == y.candidate);
    same_wire(&a, &b);
    assert(ki_game_save(&a, wire, sizeof wire) == n && ki_game_load(&b, wire, n));
    a.simulation.fighters[p].action_mask = b.simulation.fighters[p].action_mask = 2;
    x = select_raw(&a, p, 0, 0);
    y = select_raw(&b, p, 0, 0);
    assert(x.action == 2 && y.action == 2);
    same_wire(&a, &b);
    assert(!memcmp(&untouched.cpu_ai_state, &other.cpu_ai_state, sizeof other.cpu_ai_state));
}

static void pending(unsigned p) {
    KiGame g, old;
    initialize(&g, p);
    g.combat.commands[p].pending = 2;
    g.combat.commands[p].pending_metadata = 0x36;
    g.combat.players[p].flags = 4; /* Retained inactive flag; animation is idle. */
    g.combat.input.held[p] = 0xffff;
    g.combat.input.pressed[p] = 0x8000; /* Reserved high bit cannot become an attack. */
    g.combat.input.samples[p][18] = UINT32_MAX;
    memcpy(&old, &g, sizeof g);
    KiCommandResult r = select_raw(&g, p, 0, 0);
    assert(r.error == 0 && r.matched && r.release == 1 && r.action == -1);
    assert(!memcmp(&old, &g, sizeof g)); /* Pending retry retains its exact bytes. */
    /* Gate8 clears masks before checking the allow list, even on rejection. */
    g.combat.players[p].command_gate = 8;
    r = select_raw(&g, p, 0, 0);
    assert(!r.error && g.combat.players[p].command_gate == 0);
    assert(!g.simulation.fighters[p].action_mask && !g.simulation.fighters[p].command_mask);
    assert(!g.combat.commands[p].pending && r.action == -1);
    raw_input_unchanged(&old, &g);
}

static void invalid(void) {
    KiGame g, old;
    initialize(&g, 0);
    KiCombatHooks h = hooks(&g);
    memcpy(&old, &g, sizeof g);
    KiCommandResult r = ki_combat_select_command_raw_state(NULL, &h, &g.simulation, 0, 0, 0, 0, 0);
    assert(r.error == KI_COMMAND_BAD_CONTEXT && r.action == -1);
#define BAD(R, H, S, P, ST)                                                                        \
    do {                                                                                           \
        r = ki_combat_select_command_raw_state(R, H, S, P, ST, 0, 0, 0);                           \
        assert(r.error == KI_COMMAND_BAD_CONTEXT && r.action == -1);                               \
        assert(!memcmp(&old, &g, sizeof g));                                                       \
    } while (0)
    BAD(&g.combat, &h, NULL, 0, 0);
    BAD(&g.combat, NULL, &g.simulation, 0, 0);
    KiCombatHooks missing = {0};
    BAD(&g.combat, &missing, &g.simulation, 0, 0);
    BAD(&g.combat, &h, &g.simulation, 2, 0);
    BAD(&g.combat, &h, &g.simulation, 0, 3);
    g.combat.input.cursor = 256;
    memcpy(&old, &g, sizeof g);
    BAD(&g.combat, &h, &g.simulation, 0, 0);
    g.combat.input.cursor = 0;
    g.combat.input.count = 257;
    memcpy(&old, &g, sizeof g);
    BAD(&g.combat, &h, &g.simulation, 0, 0);
    g.combat.input.count = 0;
    g.simulation.fighters[1].character = KI_CHARACTER_COUNT;
    memcpy(&old, &g, sizeof g);
    BAD(&g.combat, &h, &g.simulation, 0, 0);
    g.simulation.fighters[1].character = 0;
    g.simulation.fighters[0].character = KI_CHARACTER_COUNT;
    memcpy(&old, &g, sizeof g);
    BAD(&g.combat, &h, &g.simulation, 0, 0);
    g.simulation.fighters[0].character = 2;
    g.simulation.fighters[0].facing = 0;
    memcpy(&old, &g, sizeof g);
    BAD(&g.combat, &h, &g.simulation, 0, 0);
#undef BAD
}

/* The first search sees six diagonal samples or seven horizontal ones
 * followed by a neutral press. The latter reaches another direction token. */
static void press_time(void) {
    uint32_t history[256] = {0};
    KiCommandContext c = {.history = history,
                          .player = 1,
                          .cursor = 1,
                          .facing = -2,
                          .distance_q8 = 90 * 256,
                          .self = {.character = 8, .flags = 0xc4, .hits = 1, .hit_action = 22},
                          .opponent = {.character = 2, .flags = 0x14},
                          .permission_mask = 63,
                          .gate = 1,
                          .pressed = 4};
    history[0] = 4u << 16;
    unsigned cycles = 0;
    for (unsigned i = 1; i <= 6; ++i) {
        history[256 - i] = 320;
    }
    assert(ki_commands_press_cycles(&c, &cycles) && cycles == 1199);
    for (unsigned i = 1; i <= 7; ++i) {
        history[256 - i] = 256;
    }
    assert(ki_commands_press_cycles(&c, &cycles) && cycles == 1252);
    for (unsigned i = 1; i <= 2; ++i) {
        history[i] = history[0];
        c.cursor++;
        assert(ki_commands_press_cycles(&c, &cycles) && cycles == 1252 + 9 * i);
    }
    history[c.cursor++] = history[0];
    c.gate = 0;
    assert(ki_commands_press_cycles(&c, &cycles) && cycles == 1081);
    c.permission_mask = 0;
    assert(!ki_commands_press_cycles(&c, &cycles) && cycles == 1081);
    assert(!ki_commands_press_cycles(NULL, &cycles) && !ki_commands_press_cycles(&c, NULL));
    assert(ki_commands_eyedol_idle_cycles(0) == 213);
    assert(ki_commands_eyedol_idle_cycles(1) == 87);
    assert(ki_commands_eyedol_idle_cycles(2) == 21);
    assert(!ki_commands_eyedol_idle_cycles(3));
    c.self.character = 11;
    c.stance = 2;
    c.permission_mask = 63;
    assert(ki_commands_press_cycles(&c, &cycles) && cycles == 21);
    KiCommandResult empty = ki_commands_select(&c);
    assert(!empty.error && !empty.matched && empty.action == -1);
}

int main(void) {
    press_time();
    invalid();
    for (unsigned p = 0; p < 2; ++p) {
        ordinary(p);
        release_flags(p);
        canonical_mode(p);
        finish_predicate(p);
        observed_dispatch(p);
        pending(p);
        retained(p);
    }
    puts("raw command contexts passed");
    return 0;
}
