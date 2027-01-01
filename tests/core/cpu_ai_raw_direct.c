/* Source-conditioned reached03554 tests, not an original actor-loop replay.
 * Reuses the natural engine BF25 request and pinned Sabre descriptors. No VM
 * executes here: original0384C is an explicit returned continuation. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

typedef struct {
    KiGame *game;
    unsigned player, orders, draws, action;
    uint32_t old_script;
    uint8_t old_metadata;
} Observe;

static void order(void *context, unsigned player, unsigned front) {
    Observe *o = context;
    KiGame *g = o->game;
    assert(player == o->player && front == 1);
    assert(!g->combat.commands[player].queued_action);
    assert(g->combat.commands[player].action == 19);
    assert(g->combat.players[player].script == o->old_script);
    assert(g->combat.players[player].flags == 0xa5 && g->combat.players[player].hurt == 3);
    assert(g->combat.base_group[player] == 0xa5);
    assert(g->combat.commands[player].pending == 23);
    assert(g->combat.cancels[player].mask == 0x1234);
    assert(g->combat.commands[player].action_tick == 0x2345);
    assert(g->combat.commands[1 - player].received_metadata == o->old_metadata);
    ++o->orders;
}

static uint32_t random_draw(void *context) {
    Observe *o = context;
    KiGame *g = o->game;
    unsigned p = o->player;
    assert(o->orders == 1);
    assert(!g->combat.commands[p].queued_action);
    assert(g->combat.commands[p].action == o->action);
    assert(!g->combat.players[p].hurt && !g->combat.commands[p].attack_class);
    assert(g->combat.commands[p].combo == 3);
    assert(g->combat.players[p].script == o->old_script && g->combat.players[p].flags == 0xa5);
    assert(g->combat.base_group[p] == 0xa5);
    assert(g->combat.commands[p].pending == 23 && g->combat.cancels[p].mask == 0x1234);
    assert(g->combat.commands[p].action_tick == 0x2345);
    assert(g->combat.commands[1 - p].received_metadata == o->old_metadata);
    ++o->draws;
    return 0;
}

static void initialize(KiGame *g, unsigned p, unsigned action) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    g->simulation.tick = 555;
    KiFighter *f = &g->simulation.fighters[p];
    f->animation = KI_ANIM_LANDING;
    f->motion_controls = true;
    f->airborne = true;
    f->guard_interrupt = true;
    f->push_notice = 0xa5b6c7d8;
    f->walk_phase_q8 = 37;
    f->action_mask = 0; /* BF has already passed its producer's permissions. */
    f->command_mask = 0;
    g->combat.players[p] = (KiCombatState){.active = 1,
                                           .script = 0x8806b200u,
                                           .flags = 0xa5,
                                           .hurt = 3,
                                           .hits = 5,
                                           .timer_q8 = 1234,
                                           .frame = 7};
    g->combat.base_group[p] = 0xa5;
    g->combat.base_group[1 - p] = 0x7e;
    KiActorCommands *c = &g->combat.commands[p];
    c->queued_action = (uint8_t)action;
    c->action = 19;
    c->pending = 23;
    c->pending_metadata = 17;
    c->attack_class = 99;
    c->priority = 2;
    c->previous_reaction = 1;
    c->defense = 2;
    c->links = 4;
    c->action_tick = 0x2345;
    g->combat.cancels[p] = (KiCancelState){.mask = 0x1234, .pressed = 0x10, .script = 0x8806b200u};
    g->combat.guards[p] =
        (KiGuardState){.active = 1, .selection = 3, .guard_class = 2, .block_script = 0x8806b200u};
    g->combat.commands[1 - p].received_metadata = 77;
    g->combat.ai_actors[1 - p].hint = (KiCpuAiHint){49, 51, 53};
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
    /* Original BF branch bypasses these gates. They cannot become synthetic
     * consumer permission/round/result restrictions. */
    g->cpu_ai_state.reserved[8] = 255;
    g->cpu_ai_state.reserved[9] = 128;
    g->cpu_ai_state.reserved[10] = 255;
    g->cpu_ai_state.reserved[11] = 128;
    g->combat.round_ticks = 255;
    g->combat.finish_committed = 1;
    g->combat.announcer.ultra_mode = 2;
}

static KiCombatHooks hooks(KiGame *g, Observe *o, KiCombatAiHintHooks *ai, unsigned p,
                           unsigned action, uint8_t mode) {
    *o = (Observe){.game = g,
                   .player = p,
                   .action = action,
                   .old_script = g->combat.players[p].script,
                   .old_metadata = 77};
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = random_draw,
                                .random_context = o,
                                .result_owner = mode,
                                .action = ki_cpu_ai_hint_action_to};
    return (KiCombatHooks){.context = o, .order = order, .ai_hints = ai};
}

static void expected_dispatch(KiGame *e, unsigned p, unsigned action, uint8_t mode) {
    /* Independent original Sabre descriptor tuples (script,group,flags,combo).
     * action37 is retained natural AI request BF25; execution here is conditioned. */
    uint32_t script = action == 11 ? 0x8806b486u : action == 32 ? 0x8806c73cu : 0x8806cb32u;
    unsigned group = action == 11 ? 11 : action == 32 ? 67 : 69;
    unsigned flags = action == 11 ? 1 : action == 32 ? 6 : 4;
    KiCombatState *s = &e->combat.players[p];
    unsigned hits = s->hits;
    e->combat.base_group[p] = (uint8_t)group; /* Source06514, before34/20. */
    *s = (KiCombatState){.script = script,
                         .action = action,
                         .group = group,
                         .flags = flags,
                         .active = 1,
                         .hits = hits};
    KiActorCommands *c = &e->combat.commands[p];
    c->queued_action = 0;
    if (action != 11) {
        c->action = (uint8_t)action;
    }
    c->priority = c->previous_reaction = c->defense = c->attack_class = 0;
    c->pending = c->links = 0;
    c->combo = action == 32 ? 3 : 0;
    c->action_tick = 0xbeef;
    e->combat.cancels[p].mask = e->combat.cancels[p].pressed = 0;
    e->combat.guards[p].active = e->combat.guards[p].selection = e->combat.guards[p].guard_class =
        0;
    e->combat.guards[p].block_script = 0;
    KiFighter *f = &e->simulation.fighters[p];
    f->guard_interrupt = false;
    f->push_notice &= ~UINT32_C(255);
    f->walk_phase_q8 = 0;
    f->action_mask = f->command_mask = 0;
    f->reaction_lock = false;
    f->combat_lock = f->action_visual = true;
    f->crouching = (flags & 1) != 0;
    if (action == 32 && !mode) {
        e->combat.ai_actors[1 - p].hint.category = 32;
        e->combat.ai_actors[1 - p].hint.delay = 9;
        e->cpu_ai_state.hints.delay[32] = 8;
    }
}

static void dispatch(unsigned p, unsigned action, uint8_t mode) {
    KiGame g, expected;
    initialize(&g, p, action);
    expected = g;
    Observe o;
    KiCombatAiHintHooks ai;
    KiCombatHooks h = hooks(&g, &o, &ai, p, action, mode);
    KiRawDirectResult r =
        ki_combat_consume_direct_raw_state(&g.combat, &h, &g.simulation, p, 0xbeef);
    assert(r.status == KI_RAW_DIRECT_DISPATCHED && r.action == action &&
           r.source_address == 0x8800384cu);
    assert(o.orders == 1 && o.draws == (unsigned)(action == 32 && !mode));
    assert(g.combat.base_group[p] == g.combat.players[p].group);
    assert(g.combat.base_group[1 - p] == 0x7e);
    expected_dispatch(&expected, p, action, mode);
    assert(!memcmp(&g, &expected, sizeof g)); /* Every untouched owner/padding byte. */
    KiGame once = g;
    r = ki_combat_consume_direct_raw_state(&g.combat, &h, &g.simulation, p, 123);
    assert(r.status == KI_RAW_DIRECT_EMPTY && !r.action && r.source_address == 0x88003568u);
    assert(o.orders == 1 && !memcmp(&g, &once, sizeof g));
}

static void restore(unsigned p) {
    KiGame g, resumed, other;
    initialize(&g, p, 37);
    uint8_t wire[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&resumed, wire, n));
    Observe x, y, z;
    KiCombatAiHintHooks ax, ay, az;
    KiCombatHooks hx = hooks(&g, &x, &ax, p, 37, 0), hy = hooks(&resumed, &y, &ay, p, 37, 0);
    initialize(&other, 1 - p, 11);
    KiCombatHooks hz = hooks(&other, &z, &az, 1 - p, 11, 0);
    KiRawDirectResult rx =
        ki_combat_consume_direct_raw_state(&g.combat, &hx, &g.simulation, p, 0xbeef);
    assert(ki_combat_consume_direct_raw_state(&other.combat, &hz, &other.simulation, 1 - p, 0xbeef)
               .status == KI_RAW_DIRECT_DISPATCHED);
    KiRawDirectResult ry =
        ki_combat_consume_direct_raw_state(&resumed.combat, &hy, &resumed.simulation, p, 0xbeef);
    assert(rx.status == ry.status && rx.action == ry.action &&
           rx.source_address == ry.source_address);
    assert(ki_game_save(&g, a, sizeof a) == n && ki_game_save(&resumed, b, sizeof b) == n &&
           !memcmp(a, b, n));
}

static void copied(unsigned p) {
    /* The queue holds an operand from the previous identity. Select with
     * the new ID, preserving the action interpretation of bytes 4 and 5. */
    static const struct {
        unsigned character, action, index;
    } cases[] = {
        {KI_CHARACTER_COMBO, 89, 6}, {KI_CHARACTER_CINDER, 113, 15}, {KI_CHARACTER_EYEDOL, 96, 55}};

    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        KiGame g;
        unsigned id = cases[i].character, action = cases[i].action;
        initialize(&g, p, action);
        g.simulation.fighters[p].character = id;
        g.hud.players[p].character = KI_CHARACTER_SPINAL;
        g.combat.commands[p].morph_character = ki_character_original(KI_CHARACTER_SPINAL);
        g.combat.commands[p].morph_palette = ki_combat_default_palette(KI_CHARACTER_SPINAL);
        g.combat.commands[p].body_palette = 128 | ki_combat_default_palette(id);
        uint8_t wire[KI_GAME_STATE_CAPACITY];
        size_t length = ki_game_save(&g, wire, sizeof wire);
        KiGame resumed;
        assert(length && ki_game_load(&resumed, wire, length));
        assert(resumed.combat.commands[p].queued_action == action);
        g = resumed;
        Observe o;
        KiCombatAiHintHooks ai;
        KiCombatHooks h = hooks(&g, &o, &ai, p, action, 255);
        KiRawDirectResult r =
            ki_combat_consume_direct_raw_state(&g.combat, &h, &g.simulation, p, 42);
        assert(r.status == KI_RAW_DIRECT_DISPATCHED && r.action == action && o.orders == 1);
        const unsigned char *bytes = reaction_defs[id][cases[i].index];
        const KiCombatState *state = &g.combat.players[p];
        assert(state->script == read_le32(bytes) && state->group == bytes[4]);
        assert(state->flags == bytes[6] && !state->reaction && state->action == action);
        assert(g.combat.commands[p].combo == bytes[7] && g.combat.commands[p].action_tick == 42);
    }
    unsigned saved = ki_character_original(KI_CHARACTER_SPINAL);
    assert(!copied_action_bytes(KI_CHARACTER_CINDER, 95, saved));
    assert(!copied_action_bytes(KI_CHARACTER_CINDER, 96, saved));
    assert(!copied_action_bytes(KI_CHARACTER_EYEDOL, 113, saved));
    assert(!copied_action_bytes(KI_CHARACTER_COMBO, 89, 0));
}

static void invalid(unsigned p) {
    KiGame g, before;
    initialize(&g, p, 87); /* First descriptor outside the retained Sabre action bank. */
    before = g;
    Observe o;
    KiCombatAiHintHooks ai;
    KiCombatHooks h = hooks(&g, &o, &ai, p, 87, 0);
    KiRawDirectResult r =
        ki_combat_consume_direct_raw_state(&g.combat, &h, &g.simulation, p, 0xbeef);
    assert(r.status == KI_RAW_DIRECT_UNSUPPORTED_ACTION && r.action == 87 &&
           r.source_address == 0x88006430u);
    assert(o.orders == 1 && !o.draws);
    before.combat.commands[p].queued_action = 0;
    before.combat.commands[p].action = 87;
    before.combat.commands[p].attack_class = 0;
    before.combat.players[p].hurt = 0;
    before.combat.players[p].error = 0x88006430u;
    assert(!memcmp(&g, &before, sizeof g));
    initialize(&g, p, 37);
    before = g;
    KiCombatHooks missing = h;
    missing.order = NULL;
    assert(ki_combat_consume_direct_raw_state(&g.combat, &missing, &g.simulation, p, 0).status ==
           KI_RAW_DIRECT_BAD_CONTEXT);
    missing = h;
    missing.ai_hints = NULL;
    assert(ki_combat_consume_direct_raw_state(&g.combat, &missing, &g.simulation, p, 0).status ==
           KI_RAW_DIRECT_BAD_CONTEXT);
    KiCombatAiHintHooks absent_action = ai;
    absent_action.action = NULL;
    missing = h;
    missing.ai_hints = &absent_action;
    assert(ki_combat_consume_direct_raw_state(&g.combat, &missing, &g.simulation, p, 0).status ==
           KI_RAW_DIRECT_BAD_CONTEXT);
    assert(ki_combat_consume_direct_raw_state(&g.combat, &h, &g.simulation, 2, 0).status ==
           KI_RAW_DIRECT_BAD_CONTEXT);
    assert(!memcmp(&g, &before, sizeof g));
}

int main(void) {
    for (unsigned p = 0; p < 2; ++p) {
        dispatch(p, 37, 0);
        dispatch(p, 11, 0);
        dispatch(p, 32, 0);
        dispatch(p, 32, 255);
        restore(p);
        invalid(p);
        copied(p);
    }
    puts("PASS raw BF consumer both slots/consume-once/precleanup painter/opponent47/F6/no "
         "regate/partial stop/codec; SOURCE-CONDITIONED");
    return 0;
}
