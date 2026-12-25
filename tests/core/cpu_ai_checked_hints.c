/* SOURCE-CONDITIONED checked producer/consumer failure tests. These do not
 * establish a natural CPU bout, native Count or original-AI activation. */
#define main legacy_hint_hooks_main
#include "cpu_ai_hint_hooks.c"
#undef main

typedef struct {
    KiGame *game;
    unsigned slot, calls, successes, fail_at, legacy_calls, reads, orders;
    uint32_t value, shared, source_pc, read_addresses[4];
    bool advance_shared, fail_read, inspect_action;
} CheckedHintInput;

static bool hint_checked(void *context, uint32_t *value) {
    CheckedHintInput *i = context;
    if (i->inspect_action) {
        KiGame *g = i->game;
        unsigned p = i->slot;
        assert(g->combat.players[p].script == i->source_pc);
        assert(g->combat.players[p].flags == 0xa5);
        assert(!g->combat.players[p].hurt && !g->combat.commands[p].attack_class);
        assert(g->combat.commands[p].pending == 23 && g->combat.cancels[p].mask == 0x1234);
        assert(!g->simulation.fighters[p].guard_interrupt);
    }
    ++i->calls;
    if (i->calls == i->fail_at) {
        *value = 0xdeadbeefu;
        return false;
    }
    ++i->successes;
    *value = i->advance_shared ? ki_cpu_ai_random_advance(&i->shared, 0x12345678u) : i->value;
    return true;
}

static uint32_t hint_legacy(void *context) {
    CheckedHintInput *i = context;
    ++i->legacy_calls;
    ++i->successes;
    if (i->advance_shared) {
        return ki_cpu_ai_random_advance(&i->shared, 0x12345678u);
    }
    return i->value;
}

static bool hint_read(void *context, uint32_t address, uint8_t *value) {
    CheckedHintInput *i = context;
    assert(i->successes && i->reads < 4);
    i->read_addresses[i->reads++] = address;
    if (i->fail_read) {
        return false;
    }
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static void hint_order(void *context, unsigned p, unsigned front) {
    CheckedHintInput *i = context;
    assert(p == i->slot && front == 1 && !i->game->combat.commands[p].queued_action);
    assert(i->game->combat.players[p].script == i->source_pc);
    assert(i->game->combat.commands[p].action == 19);
    ++i->orders;
}

static KiCombatAiHintHooks checked_family(KiGame *g, CheckedHintInput *i) {
    return (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                 .random = hint_legacy,
                                 .random_context = i,
                                 .action = ki_cpu_ai_hint_action_to,
                                 .opcode60 = ki_cpu_ai_hint_opcode60,
                                 .read_byte = hint_read,
                                 .read_context = i,
                                 .random_checked = hint_checked,
                                 .action_checked = ki_cpu_ai_hint_action_to_checked,
                                 .opcode60_checked = ki_cpu_ai_hint_opcode60_checked};
}

static void same_codec(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n && ki_game_save(b, y, sizeof y) == n);
    assert(!memcmp(x, y, n));
}

static void partial_restore(KiGame *g, KiGame *restored) {
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(g, wire, sizeof wire);
    assert(n && ki_game_load(restored, wire, n));
    same_codec(g, restored);
}

static void checked_leaf_matrix(void) {
    const uint32_t words[] = {0, 0xffffffffu, 0x12345600u, 0x123456ffu, 8, 7};
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned w = 0; w < sizeof words / sizeof *words; ++w) {
            KiCpuAiHints old, checked;
            ki_cpu_ai_hints_initialize(&old, 20);
            checked = old;
            KiCpuAiHintActor a[2] = {{.character = 3, .flags = 255, .danger = 1},
                                     {.character = 4, .flags = 255, .danger = 1}};
            KiCpuAiHintActor b[2];
            memcpy(b, a, sizeof a);
            CheckedHintInput l = {.value = words[w]}, c = l;
            bool publish = ki_cpu_ai_hint_action(&old, a, p, 32, 0, hint_legacy, &l);
            KiCpuAiHintResult r =
                ki_cpu_ai_hint_action_checked(&checked, b, p, 32, 0, hint_checked, &c);
            assert(r.status == KI_CPU_AI_HINT_COMPLETE && r.published == publish &&
                   !r.source_address);
            assert(l.legacy_calls == 1 && c.calls == 1 && !c.legacy_calls);
            assert(!memcmp(a, b, sizeof a) && !memcmp(&old, &checked, sizeof old));
            ki_cpu_ai_hint_reaction(a, p, 29, 0, hint_legacy, &l);
            r = ki_cpu_ai_hint_reaction_checked(b, p, 29, 0, hint_checked, &c);
            assert(r.status == KI_CPU_AI_HINT_COMPLETE && r.published && c.calls == 2);
            assert(!memcmp(a, b, sizeof a));
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        KiCpuAiHints h;
        ki_cpu_ai_hints_initialize(&h, 20);
        KiCpuAiHints before = h;
        KiCpuAiHintActor a[2] = {{.character = 3}, {.character = 4}}, before_a[2];
        memcpy(before_a, a, sizeof a);
        CheckedHintInput i = {.fail_at = 1, .shared = 0x98765432u};
        KiCpuAiHintResult r = ki_cpu_ai_hint_action_checked(&h, a, p, 32, 0, hint_checked, &i);
        assert(r.status == KI_CPU_AI_HINT_UNSUPPORTED_RANDOM && !r.published &&
               r.source_address == 0x88006484u);
        assert(i.calls == 1 && !i.successes && i.shared == 0x98765432u);
        assert(!memcmp(&h, &before, sizeof h) && !memcmp(a, before_a, sizeof a));
        i.calls = 0;
        r = ki_cpu_ai_hint_reaction_checked(a, p, 20, 0, hint_checked, &i);
        assert(r.status == KI_CPU_AI_HINT_UNSUPPORTED_RANDOM && r.source_address == 0x880072a4u);
        assert(!memcmp(a, before_a, sizeof a));
        for (unsigned guard = 0; guard < 4; ++guard) {
            i.calls = 0;
            a[p].character = guard == 2 ? 2 : 3;
            r = ki_cpu_ai_hint_action_checked(&h, a, p,
                                              guard == 0   ? 0
                                              : guard == 1 ? 40
                                                           : 32,
                                              guard == 3 ? 1 : 0, hint_checked, &i);
            assert(r.status == KI_CPU_AI_HINT_GUARDED && !r.published && !i.calls);
        }
        r = ki_cpu_ai_hint_action_to_checked(&h, &a[1 - p].hint, 3, 32, 0, NULL, NULL);
        assert(r.status == KI_CPU_AI_HINT_UNSUPPORTED_RANDOM);
        r = ki_cpu_ai_hint_reaction_checked(a, p, 20, 0, NULL, NULL);
        assert(r.status == KI_CPU_AI_HINT_UNSUPPORTED_RANDOM);
        KiCpuAiHintOpcode60Result v = ki_cpu_ai_hint_opcode60_checked(
            &h, &a[1 - p].hint, 0x88048062u, NULL, NULL, NULL, NULL);
        assert(v.status == KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_RANDOM &&
               v.source_address == 0x880079bcu);
    }
    puts("CHECKED_HINT_LEAVES source6484_72A4_79BC both_slots guards zero_fullword poisoned_false "
         "legacy_exact passed");
}

typedef struct {
    unsigned draws, reads, fail_read;
    uint8_t operand;
    bool fail_draw;
    uint32_t value, addresses[2];
} HintLeafOrder;

static bool hint_leaf_draw(void *context, uint32_t *value) {
    HintLeafOrder *i = context;
    assert(!i->reads && !i->draws);
    ++i->draws;
    *value = i->value;
    return !i->fail_draw;
}

static uint32_t hint_leaf_legacy(void *context) {
    uint32_t value;
    assert(hint_leaf_draw(context, &value));
    return value;
}

static bool hint_leaf_read(void *context, uint32_t address, uint8_t *value) {
    HintLeafOrder *i = context;
    assert(i->draws == 1 && !i->fail_draw && i->reads < 2);
    i->addresses[i->reads++] = address;
    if (i->reads == i->fail_read) {
        return false;
    }
    if (i->reads == 1) {
        assert(address == 0x88048064u);
        *value = i->operand;
        return true;
    }
    assert(address == 0x880353d3u + i->operand);
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static void checked_opcode_leaf_order(void) {
    for (unsigned failure = 0; failure < 4; ++failure) {
        KiCpuAiHints hints;
        ki_cpu_ai_hints_initialize(&hints, 20);
        KiCpuAiHints before = hints;
        KiCpuAiHint hint = {49, 51, 53}, old = hint;
        HintLeafOrder i = {.operand = 7,
                           .fail_draw = failure == 1,
                           .fail_read = failure == 2   ? 1
                                        : failure == 3 ? 2
                                                       : 0,
                           .value = 0x12345600u};
        KiCpuAiHintOpcode60Result r = ki_cpu_ai_hint_opcode60_checked(
            &hints, &hint, 0x88048062u, hint_leaf_read, &i, hint_leaf_draw, &i);
        assert(i.draws == 1);
        if (failure) {
            assert(r.source_address == (failure == 1   ? 0x880079bcu
                                        : failure == 2 ? 0x880079c4u
                                                       : 0x880079e8u));
            assert(i.reads == (failure == 1 ? 0u : failure == 2 ? 1u : 2u));
            assert(!memcmp(&hints, &before, sizeof hints) && !memcmp(&hint, &old, sizeof hint));
        } else {
            assert(r.status == KI_CPU_AI_HINT_OPCODE60_COMPLETE && r.published && r.category == 22);
            HintLeafOrder l = {.operand = 7, .value = 0x12345600u};
            KiCpuAiHintOpcode60Result legacy_result = ki_cpu_ai_hint_opcode60(
                &before, &old, 0x88048062u, hint_leaf_read, &l, hint_leaf_legacy, &l);
            assert(legacy_result.status == r.status && legacy_result.published == r.published &&
                   legacy_result.category == r.category);
            assert(!memcmp(&hints, &before, sizeof hints) && !memcmp(&hint, &old, sizeof hint));
        }
    }
    puts("CHECKED_HINT_READORDER draw_before_operand2_before_remap failure79BC_79C4_79E8 "
         "no_prefetch passed");
}

static void checked_action_success(unsigned p) {
    KiGame l, c;
    setup(&l, p, KI_CHARACTER_SABREWULF, 0x8806b200u);
    c = l;
    CheckedHintInput li = {.game = &l, .slot = p, .value = 0xffffffffu}, ci = li;
    ci.game = &c;
    KiCombatAiHintHooks la = checked_family(&l, &li), ca = checked_family(&c, &ci);
    la.random_checked = NULL;
    la.action_checked = NULL;
    la.opcode60_checked = NULL;
    /* Both interfaces: checked wins over legacy in slot0, checked-only in slot1. */
    if (p) {
        ca.random = NULL;
        ca.action = NULL;
        ca.opcode60 = NULL;
    }
    KiCombatHooks lh = {.ai_hints = &la}, ch = {.ai_hints = &ca};
    assert(
        select_action_ordered(&l.combat, &lh, &l.simulation, p, 32, 0, ACTION_RAW_COMMAND, 0xbeef));
    assert(
        select_action_ordered(&c.combat, &ch, &c.simulation, p, 32, 0, ACTION_RAW_COMMAND, 0xbeef));
    assert(li.legacy_calls == 1 && ci.calls == 1 && !ci.legacy_calls);
    same_codec(&l, &c);
}

static void checked_action_stops(unsigned p) {
    KiGame g, restored;
    setup(&g, p, KI_CHARACTER_SABREWULF, 0x8806b200u);
    g.combat.cancels[p].mask = 0x1234;
    g.combat.commands[p].pending = 23;
    g.combat.commands[p].attack_class = 99;
    g.combat.commands[p].priority = 17;
    g.combat.commands[p].action_tick = 0x2345;
    g.combat.players[p].hurt = 99;
    g.simulation.fighters[p].guard_interrupt = true;
    g.simulation.fighters[p].action_mask = 0x123;
    g.simulation.fighters[p].command_mask = 0x456;
    g.combat.commands[p].queued_action = 32;
    g.combat.commands[p].action = 19;
    CheckedHintInput i = {
        .game = &g, .slot = p, .source_pc = 0x8806b200u, .fail_at = 1, .inspect_action = true};
    KiCombatAiHintHooks ai = checked_family(&g, &i);
    KiCombatHooks hooks = {.ai_hints = &ai, .order = hint_order, .context = &i};
    KiGame before = g;
    KiRawDirectResult r =
        ki_combat_consume_direct_raw_state(&g.combat, &hooks, &g.simulation, p, 0xbeef);
    assert(r.status == KI_RAW_DIRECT_UNSUPPORTED_RANDOM && r.action == 32 &&
           r.source_address == 0x88006484u);
    assert(i.calls == 1 && i.orders == 1 && !i.legacy_calls && !i.reads);
    assert(!g.combat.commands[p].queued_action && g.combat.commands[p].action == 32);
    assert(g.combat.players[p].error == 0x88006484u && g.combat.players[p].script == i.source_pc);
    assert(g.combat.players[p].flags == 0xa5 && !g.combat.players[p].hurt);
    assert(g.combat.commands[p].priority == 17 && g.combat.commands[p].pending == 23);
    assert(g.combat.commands[p].action_tick == 0x2345 && g.combat.cancels[p].mask == 0x1234);
    assert(g.simulation.fighters[p].action_mask == 0x123 &&
           g.simulation.fighters[p].command_mask == 0x456);
    assert(!memcmp(&g.cpu_ai_state.hints, &before.cpu_ai_state.hints, sizeof g.cpu_ai_state.hints));
    assert(!memcmp(&g.combat.ai_actors, &before.combat.ai_actors, sizeof g.combat.ai_actors));
    partial_restore(&g, &restored);
    KiGame stopped = g;
    r = ki_combat_consume_direct_raw_state(&g.combat, &hooks, &g.simulation, p, 0xbeef);
    assert(r.status == KI_RAW_DIRECT_STOPPED && i.calls == 1 && i.orders == 1);
    same_codec(&g, &stopped);
    i.game = &restored;
    ai.shared = &restored.cpu_ai_state.hints;
    r = ki_combat_consume_direct_raw_state(&restored.combat, &hooks, &restored.simulation, p,
                                           0xbeef);
    assert(r.status == KI_RAW_DIRECT_STOPPED && i.calls == 1);
    same_codec(&g, &restored);
    /* An explicit new guarded action clears the stop without another draw. */
    i.inspect_action = false;
    ai.result_owner = 1;
    assert(select_action_ordered(&restored.combat, &hooks, &restored.simulation, p, 32, 0,
                                 ACTION_RAW_DIRECT, 0));
    assert(!restored.combat.players[p].error && i.calls == 1);
    /* Actual raw actor phase surfaces the failing6484, not dispatched0384C. */
    setup(&g, p, KI_CHARACTER_SABREWULF, 0x8806b200u);
    g.combat.commands[p].queued_action = 32;
    g.combat.commands[p].action = 19;
    g.simulation.fighters[p].shadow_height_q8 = 3000;
    i = (CheckedHintInput){.game = &g, .slot = p, .source_pc = 0x8806b200u, .fail_at = 1};
    ai = checked_family(&g, &i);
    KiInput input = {0};
    KiRawActorPhaseResult phase =
        ki_combat_actor_phase_raw_state(&g.combat, &hooks, &g.simulation, p, &input, 0xbeef);
    assert(phase.status == KI_RAW_ACTOR_UNSUPPORTED && phase.source_address == 0x88006484u);
    assert(phase.direct.status == KI_RAW_DIRECT_UNSUPPORTED_RANDOM && !phase.vm_calls &&
           i.calls == 1);
}

static void checked_vm_stops(unsigned p, bool later_failure) {
    KiGame g, restored;
    setup(&g, p, KI_CHARACTER_COMBO, 0x88048062u);
    CheckedHintInput i = {.game = &g,
                          .slot = p,
                          .fail_at = later_failure ? 2 : 1,
                          .advance_shared = true,
                          .shared = 0xabcdef12u};
    KiCombatAiHintHooks ai = checked_family(&g, &i);
    KiCombatHooks hooks = {.ai_hints = &ai};
    if (later_failure) {
        assert(ki_cpu_ai_hint_action_to_checked(ai.shared, &g.combat.ai_actors[1 - p].hint, 3, 32,
                                                0, hint_checked, &i)
                   .status == KI_CPU_AI_HINT_COMPLETE);
    }
    KiGame before = g;
    uint32_t shared_before = i.shared;
    KiInput input = {0};
    advance_fighter_script(&g.combat, &hooks, &g.simulation, p, &input);
    assert(g.combat.players[p].error == 0x880079bcu && g.combat.players[p].script == 0x88048062u);
    assert(i.calls == (later_failure ? 2u : 1u) && i.successes == (unsigned)later_failure);
    assert(!i.legacy_calls && !i.reads && i.shared == shared_before);
    assert(!memcmp(&g.cpu_ai_state.hints, &before.cpu_ai_state.hints, sizeof g.cpu_ai_state.hints));
    assert(!memcmp(g.combat.ai_actors, before.combat.ai_actors, sizeof g.combat.ai_actors));
    partial_restore(&g, &restored);
    KiGame stopped = g;
    advance_fighter_script(&g.combat, &hooks, &g.simulation, p, &input);
    same_codec(&g, &stopped);
    i.game = &restored;
    ai.shared = &restored.cpu_ai_state.hints;
    advance_fighter_script(&restored.combat, &hooks, &restored.simulation, p, &input);
    assert(i.calls == (later_failure ? 2u : 1u));
    same_codec(&g, &restored);
}

static void checked_vm_read_stop(unsigned p) {
    KiGame g, restored;
    setup(&g, p, KI_CHARACTER_COMBO, 0x88048062u);
    CheckedHintInput i = {
        .game = &g, .slot = p, .fail_read = true, .advance_shared = true, .shared = 0xabcdeff1u};
    KiCombatAiHintHooks ai = checked_family(&g, &i);
    KiCombatHooks hooks = {.ai_hints = &ai};
    KiInput input = {0};
    advance_fighter_script(&g.combat, &hooks, &g.simulation, p, &input);
    assert(g.combat.players[p].error == 0x880079e8u && g.combat.players[p].script == 0x88048062u);
    assert(i.calls == 1 && i.successes == 1 && i.reads == 1 && i.read_addresses[0] == 0x880353dau);
    uint32_t rng_after = i.shared;
    partial_restore(&g, &restored);
    KiGame stopped = g;
    i.fail_read = false;
    advance_fighter_script(&g.combat, &hooks, &g.simulation, p, &input);
    assert(i.calls == 1 && i.shared == rng_after && i.reads == 1);
    same_codec(&g, &stopped);
    i.game = &restored;
    ai.shared = &restored.cpu_ai_state.hints;
    advance_fighter_script(&restored.combat, &hooks, &restored.simulation, p, &input);
    assert(i.calls == 1 && i.shared == rng_after);
    same_codec(&g, &restored);
}

static void checked_success_interleave(unsigned p) {
    KiGame l, c;
    setup(&l, p, KI_CHARACTER_COMBO, 0x88048062u);
    c = l;
    CheckedHintInput li = {.game = &l, .slot = p, .advance_shared = true, .shared = 0x12345678u},
                     ci = li;
    ci.game = &c;
    KiCombatAiHintHooks la = checked_family(&l, &li), ca = checked_family(&c, &ci);
    la.random_checked = NULL;
    la.action_checked = NULL;
    la.opcode60_checked = NULL;
    KiCombatHooks lh = {.ai_hints = &la}, ch = {.ai_hints = &ca};
    KiInput input = {0};
    advance_fighter_script(&c.combat, &ch, &c.simulation, p, &input);
    advance_fighter_script(&l.combat, &lh, &l.simulation, p, &input);
    assert(li.legacy_calls == 1 && ci.calls == 1 && !ci.legacy_calls && ci.shared == li.shared);
    assert(ci.reads == 1 && ci.read_addresses[0] == 0x880353dau);
    same_codec(&c, &l);
    KiGame restored;
    partial_restore(&c, &restored);
    CheckedHintInput ri = ci;
    ri.game = &restored;
    ri.reads = 0;
    ci.reads = 0;
    ca.shared = &c.cpu_ai_state.hints;
    KiCombatAiHintHooks ra = checked_family(&restored, &ri);
    KiCombatHooks rh = {.ai_hints = &ra};
    /* Rebind actual shared word and hooks after codec restore; callback state
     * is caller-owned and deliberately absent from the codec. */
    c.combat.players[p].script = restored.combat.players[p].script = 0x88048062u;
    c.combat.players[p].timer_q8 = restored.combat.players[p].timer_q8 = 0;
    advance_fighter_script(&restored.combat, &rh, &restored.simulation, p, &input);
    advance_fighter_script(&c.combat, &ch, &c.simulation, p, &input);
    assert(ri.shared == ci.shared && ri.calls == ci.calls);
    same_codec(&c, &restored);
}

static KiCpuAiHintResult jump_forced_stop(KiCpuAiHints *h, KiCpuAiHint *o, uint8_t ch,
                                          uint8_t category, uint8_t mode, KiCpuAiRandomChecked rng,
                                          void *context) {
    (void)h;
    (void)o;
    (void)ch;
    (void)mode;
    (void)rng;
    (void)context;
    assert(category == 0);
    return (KiCpuAiHintResult){KI_CPU_AI_HINT_UNSUPPORTED_RANDOM, false, 0x88006484u};
}

static void checked_jump_admission(void) {
    KiGame g;
    setup(&g, 0, KI_CHARACTER_SABREWULF, 0x8806b200u);
    g.combat.players[0].flags = 0;
    g.combat.players[0].active = 0;
    g.combat.input.held[0] = 0x40;
    g.simulation.fighters[0].action_mask = 0x40;
    g.simulation.fighters[0].command_mask = 0x123;
    g.simulation.fighters[0].motion_axis_x = 111;
    g.simulation.fighters[0].motion_axis_z = 222;
    CheckedHintInput i = {.game = &g};
    KiCombatAiHintHooks ai = checked_family(&g, &i);
    KiCombatHooks hooks = {.ai_hints = &ai};
    KiGame before = g;
    ai.action_checked =
        jump_forced_stop; /* Propagation dependency injection ONLY:
                           * real Sabre action12 category0 is guarded and never requests random. */
    KiRawMotionResult r = ki_combat_jump_raw_hooks_state(&g.combat, &hooks, &g.simulation, 0, 0, 0);
    assert(r.status == KI_RAW_MOTION_UNSUPPORTED_RANDOM && r.missing_frame == 0x88006484u &&
           !i.calls);
    assert(g.simulation.fighters[0].action_mask == 0x40 &&
           g.simulation.fighters[0].command_mask == 0x123);
    assert(g.simulation.fighters[0].motion_axis_x == 111 &&
           g.simulation.fighters[0].motion_axis_z == 222);
    assert(g.simulation.fighters[0].velocity_y_q8 == 2816 &&
           g.simulation.fighters[0].gravity == 152);
    g = before;
    ai.action_checked = ki_cpu_ai_hint_action_to_checked;
    r = ki_combat_jump_raw_hooks_state(&g.combat, &hooks, &g.simulation, 0, 0, 0);
    assert(r.status == KI_RAW_MOTION_JUMP_STARTED && !i.calls && !g.combat.players[0].error);
    assert(g.simulation.fighters[0].action_mask == 63);
    for (unsigned missing = 0; missing < 4; ++missing) {
        g = before;
        ai = checked_family(&g, &i);
        if (missing == 0) {
            ai.random_checked = NULL;
        }
        if (missing == 1) {
            ai.action_checked = NULL;
        }
        if (missing == 2) {
            ai.opcode60_checked = NULL;
        }
        if (missing == 3) {
            ai.read_byte = NULL;
        }
        assert(!ki_combat_ai_hints_ready(&ai, false));
        r = ki_combat_jump_raw_hooks_state(&g.combat, &hooks, &g.simulation, 0, 0, 0);
        assert(r.status == KI_RAW_MOTION_BAD_CONTEXT && !i.calls && !i.legacy_calls);
        same_codec(&g, &before);
        uint8_t raw[14] = {0};
        assert(!ki_game_step_raw_actors(&g, NULL, g.simulation.tick, raw, NULL, NULL, NULL, NULL,
                                        NULL, &ai, NULL));
        same_codec(&g, &before);
    }
}

static void checked_outer_stops(void) {
    KiGame g;
    setup(&g, 0, KI_CHARACTER_SABREWULF, 0x8806b200u);
    CheckedHintInput i = {.game = &g, .slot = 0, .source_pc = 0x8806b200u, .fail_at = 1};
    KiCombatAiHintHooks ai = checked_family(&g, &i);
    KiCombatRawActorHooks raw = {.slots = 3, .frame_clock = 0xbeef};
    KiCombatHooks hooks = {.context = &i,
                           .ai_hints = &ai,
                           .raw_actors = &raw,
                           .order = hint_order,
                           .finishing_locks = &g.cpu_ai_state.reserved[8],
                           .match_clock = &g.match_clock};
    KiInput inputs[2] = {{0}};
    uint8_t input14[14] = {0};
    KiGame before = g;
    for (unsigned slots = 0; slots < 3; ++slots) {
        raw.slots = slots;
        assert(!ki_combat_simulate_state_raw_actors(&g.combat, &hooks, &g.simulation, inputs));
        same_codec(&g, &before);
        assert(!ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input14, NULL, NULL, NULL,
                                        NULL, NULL, &ai, &raw));
        same_codec(&g, &before);
        assert(!i.calls && !i.legacy_calls);
    }
    hooks.raw_actors = NULL;
    assert(!ki_combat_simulate_state_raw_actors(&g.combat, &hooks, &g.simulation, inputs));
    assert(!ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input14, NULL, NULL, NULL, NULL,
                                    NULL, &ai, NULL));
    same_codec(&g, &before);
    assert(!i.calls && !i.legacy_calls);
    hooks.raw_actors = &raw;
    raw.slots = 3;
    /* Reached lifecycle030EC -> restored Sabre action74 -> eligible category8.
     * Failure occurs in actor_before, before raw_prepared and any physics. */
    g.combat.players[0].flags = 2;
    g.combat.commands[0].previous_reaction = 1;
    g.combat.commands[0].morph_character = (uint8_t)ki_character_original(KI_CHARACTER_SABREWULF);
    g.combat.commands[0].morph_palette = 7;
    g.simulation.fighters[0].velocity_y_q8 = 1234;
    g.simulation.fighters[0].gravity = 50;
    g.combat.players[1].timer_q8 = 65536;
    assert(action_defs[KI_CHARACTER_SABREWULF][74].hint_category == 8);
    before = g;
    assert(!ki_combat_simulate_state_raw_actors(&g.combat, &hooks, &g.simulation, inputs));
    assert(i.calls == 1 && !i.orders && !i.legacy_calls);
    assert(g.combat.players[0].error == 0x88006484u && !g.combat.commands[0].morph_character);
    assert(raw.results[0].status == KI_RAW_ACTOR_UNSUPPORTED &&
           raw.results[0].source_address == 0x88006484u);
    assert(raw.results[0].vm_error == 0x88006484u && !raw.results[0].vm_calls);
    assert(g.simulation.fighters[0].velocity_y_q8 == 1234 &&
           g.simulation.fighters[0].gravity == 50);
    assert(g.simulation.fighters[0].elevation_q8 == before.simulation.fighters[0].elevation_q8);
    assert(!memcmp(&g.simulation.fighters[1], &before.simulation.fighters[1], sizeof(KiFighter)));
    assert(!memcmp(&g.combat.players[1], &before.combat.players[1], sizeof(KiCombatState)));
    assert(g.simulation.tick == before.simulation.tick);
    KiGame stopped = g;
    assert(!ki_combat_simulate_state_raw_actors(&g.combat, &hooks, &g.simulation, inputs));
    same_codec(&g, &stopped);
    assert(i.calls == 1);
    /* A prior unrelated diagnostic stays generic STOPPED, never random failure. */
    g.combat.players[0].error = 0x880079e8u;
    KiRawDirectResult direct =
        ki_combat_consume_direct_raw_state(&g.combat, &hooks, &g.simulation, 0, 0);
    KiRawMotionResult jump =
        ki_combat_jump_raw_hooks_state(&g.combat, &hooks, &g.simulation, 0, 0, 0);
    assert(direct.status == KI_RAW_DIRECT_STOPPED && direct.source_address == 0x880079e8u);
    assert(jump.status == KI_RAW_MOTION_STOPPED && jump.missing_frame == 0x880079e8u &&
           i.calls == 1);
    puts("CHECKED_HINT_OUTER slots_NULL_0_1_2_rejected_before_history "
         "lifecycle6484_gate_before_physics_nextactor_finalize passed");
}

int main(void) {
    assert(!legacy_hint_hooks_main());
    checked_leaf_matrix();
    checked_opcode_leaf_order();
    for (unsigned p = 0; p < 2; ++p) {
        checked_action_success(p);
        checked_action_stops(p);
        checked_vm_stops(p, false);
        checked_vm_stops(p, true);
        checked_vm_read_stop(p);
        checked_success_interleave(p);
    }
    checked_jump_admission();
    checked_outer_stops();
    puts("CHECKED_HINT_COMBAT BF_not_dispatched actor6484 jump_no_later_masks_axes "
         "VM60_no_operand_or_PC retry_latch new_action passed");
    puts("CHECKED_HINT_STATE partial_codec earlier_draws retained checked_only_legacy_precedence "
         "RNG_restore_interleave passed");
    puts("CHECKED_HINTS source_conditioned complete_family no_legacy_fallback no_Count_provider "
         "AI_inactive");
    return 0;
}
