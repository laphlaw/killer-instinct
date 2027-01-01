/* Source-conditioned actual post-vertical landing→BF→VM composition.
 * Retains the two-slot legacy counterexample as a comparison, not acceptance.
 * Native Count and original whole-tick parity are outside this fixture. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <stdlib.h>

typedef struct {
    KiGame *game;
    unsigned player, events[8], count, draws, metadata, vm_group_reads;
    uint8_t incoming_vm_group34;
} Observe;

/* NEW explicitly conditioned incoming34 owner, outside Game. The old fixture
 * never captured this byte; source68word qualification proves the reached read.
 * Valid only at this fixture's first landingVM (BF0 or37; source reads BF
 * only after VM return), not a generic group getter. */
static bool landing_vm_group34(void *context, unsigned slot, uint8_t *value) {
    assert(context); /* This fixture provider requires its external Observe owner. */
    Observe *o = context;
    assert(slot == o->player && !o->vm_group_reads && !o->count && !o->draws);
    assert(o->game->combat.players[slot].script == 0x8806be54u &&
           o->game->combat.players[slot].flags == 2 &&
           o->game->simulation.fighters[slot].guard_interrupt &&
           !o->game->simulation.fighters[slot].reaction_landing &&
           (o->game->combat.commands[slot].queued_action == 0 ||
            o->game->combat.commands[slot].queued_action == 37) &&
           !o->game->combat.guards[slot].block_script);
    ++o->vm_group_reads;
    *value = o->incoming_vm_group34;
    return true;
}

static uint32_t random_draw(void *context) {
    Observe *o = context;
    ++o->draws;
    return 0;
}

static void sound(void *context, const KiSoundEvent *event) {
    Observe *o = context;
    if (event->side != o->player) {
        return;
    }
    if (event->value == 106) {
        assert(o->game->simulation.fighters[o->player].guard_interrupt);
        assert(!o->game->simulation.fighters[o->player].reaction_landing);
        assert(o->game->combat.commands[o->player].queued_action == 37);
        o->metadata = o->game->combat.commands[1 - o->player].received_metadata;
        o->events[o->count++] = 1;
    } else if (event->value == 203) {
        assert(!o->game->combat.commands[o->player].queued_action);
        assert(o->game->combat.commands[o->player].action_tick == 0xbeef);
        assert(o->game->combat.commands[1 - o->player].received_metadata == o->metadata);
        o->events[o->count++] = 3;
    }
    assert(o->count < 8);
}

static void order(void *context, unsigned player, unsigned front) {
    Observe *o = context;
    if (player != o->player) {
        return;
    }
    assert(front == 1 && o->count == 1 && o->events[0] == 1);
    KiCombatState *state = &o->game->combat.players[player];
    if (state->script != 0x8806beacu || state->air != 1) {
        fprintf(stderr, "Landing before painter: script=%08x air=%u frame=%u timer=%d\n",
                state->script, state->air, state->frame, state->timer_q8);
    }
    assert(state->script == 0x8806beacu &&
           state->air == 1); /* First landing frame18, before the second VM call. */
    assert(o->game->combat.commands[player].action_tick == 0x2345);
    assert(!o->game->combat.commands[player].queued_action);
    assert(o->game->combat.commands[1 - player].received_metadata == o->metadata);
    o->events[o->count++] = 2;
}

static void initialize(KiGame *g, unsigned p) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : KI_CHARACTER_SABREWULF,
                                 p ? KI_CHARACTER_SABREWULF : KI_CHARACTER_COMBO, 0));
    KiFighter *f = &g->simulation.fighters[p];
    f->script_rate = 208; /* Explicit source625D=0 rate; no legacy zero fallback. */
    f->animation = KI_ANIM_JUMP;
    f->motion_controls = false;
    f->airborne =
        false; /* Contradictory old derived bool; selected physical phase must repair it. */
    f->combat_lock = f->action_visual = true;
    f->reaction_landing = true;
    f->guard_interrupt = false;
    f->elevation_q8 = f->shadow_height_q8 = 3000;
    f->velocity_y_q8 = -2048;
    f->motion_rate = 256;
    f->gravity = 0;
    f->motion_frame = 9;
    f->motion_index = 6;
    f->motion_timer_q8 = 777;
    g->combat.players[p] =
        (KiCombatState){.active = 1, .air = 1, .script = 0x8806b200u, .flags = 2};
    g->combat.commands[p].queued_action = 37;
    g->combat.commands[p].action_tick = 0x2345;
    g->combat.commands[1 - p].received_metadata = 77;
    ki_cpu_ai_hints_initialize(&g->cpu_ai_state.hints, 50);
}

static KiCombatHooks hooks(KiGame *g, unsigned p, Observe *o, KiCombatAiHintHooks *ai,
                           KiCombatRawActorHooks *raw) {
    *o = (Observe){
        .game = g, .player = p, .incoming_vm_group34 = 0}; /* Newly declared conditioned input. */
    *ai = (KiCombatAiHintHooks){.shared = &g->cpu_ai_state.hints,
                                .random = random_draw,
                                .random_context = o,
                                .action = ki_cpu_ai_hint_action_to,
                                .opcode60 = ki_cpu_ai_hint_opcode60,
                                .read_byte = ki_cpu_ai_data_read_byte};
    *raw = (KiCombatRawActorHooks){.slots = 1u << p,
                                   .frame_clock = 0xbeef,
                                   .read_vm_group34 = landing_vm_group34,
                                   .vm_group34_context = o};
    return (KiCombatHooks){.context = o,
                           .order = order,
                           .sound = sound,
                           .sound_context = o,
                           .ai_hints = ai,
                           .raw_actors = raw,
                           .finishing_locks = &g->cpu_ai_state.reserved[8],
                           .read_vm_group34 = landing_vm_group34,
                           .vm_group34_context = o};
}

static void actual(unsigned p) {
    KiGame g, old;
    initialize(&g, p);
    old = g;
    Observe o;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiCombatHooks h = hooks(&g, p, &o, &ai, &raw);
    KiInput input[2] = {{0}};
    assert(ki_combat_simulate_state_raw_actors(&g.combat, &h, &g.simulation, input));
    KiRawActorPhaseResult r = raw.results[p];
    assert(r.status == KI_RAW_ACTOR_COMPLETE && r.landed && r.vm_calls == 2 &&
           r.direct.status == KI_RAW_DIRECT_DISPATCHED && r.direct.action == 37 &&
           r.source_address == 0x88003854u && !r.vm_error);
    assert(o.count == 3 && o.events[0] == 1 && o.events[1] == 2 && o.events[2] == 3 && !o.draws);
    assert(o.vm_group_reads == 1 && !g.combat.guards[p].block_group &&
           !g.combat.guards[p].block_script);
    assert(g.combat.players[p].script == 0x8806cb3cu && g.combat.players[p].frame == 3 &&
           g.combat.players[p].flags == 4 && g.combat.players[p].action == 37 &&
           g.combat.players[p].age == 1 && g.combat.players[p].timer_q8 == 1949);
    assert(g.simulation.fighters[p].shadow_height_q8 == 952 && g.simulation.fighters[p].airborne &&
           !g.simulation.fighters[p].reaction_landing && !g.simulation.fighters[p].guard_interrupt);
    assert(g.simulation.fighters[p].motion_frame == old.simulation.fighters[p].motion_frame &&
           g.simulation.fighters[p].motion_index == old.simulation.fighters[p].motion_index &&
           g.simulation.fighters[p].motion_timer_q8 == old.simulation.fighters[p].motion_timer_q8);
    assert(!memcmp(&g.combat.input, &old.combat.input, sizeof g.combat.input));
    /* The old NULL-config route remains the retained scheduling discrepancy. */
    KiCombatHooks empty_hooks = {0};
    ki_combat_simulate_state(&old.combat, &empty_hooks, &old.simulation, input);
    assert(old.combat.players[p].script == 0x8806beaeu && old.combat.players[p].action == 37);
}

static void unsupported(unsigned p) {
    KiGame g, before;
    Observe o;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    KiInput input = {0};
    for (unsigned kind = 0; kind < 4; ++kind) {
        initialize(&g, p);
        KiCombatHooks h = hooks(&g, p, &o, &ai, &raw);
        g.simulation.fighters[p].shadow_height_q8 = 952;
        uint32_t expected = 0;
        if (!kind) {
            g.simulation.fighters[p].shadow_height_q8 = 0;
            g.simulation.fighters[p].character = KI_CHARACTER_COMBO; /* Unimplemented jump table. */
            g.combat.input.held[p] = 0x40;
            expected = 0x88003350u;
        }
        if (kind == 1) {
            g.combat.cancels[p].mask = 0x8000;
            expected = 0x880033f0u;
        }
        if (kind == 2) {
            g.combat.cancels[p].mask = g.combat.cancels[p].pressed = 1;
            expected = 0x880034a8u;
        }
        if (kind == 3) {
            g.combat.guards[p].block_script = 0x8806b200u;
            g.combat.players[p].flags = 64;
            g.combat.players[p].group = g.combat.guards[p].block_group = 28;
            expected = 0x880034b0u;
        }
        before = g;
        KiRawActorPhaseResult r =
            ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
        assert(r.status == KI_RAW_ACTOR_UNSUPPORTED && r.source_address == expected && !r.vm_calls);
        if (!kind) {
            before.combat.floor_refresh[p] = 20;
        }
        assert(!memcmp(&g, &before, sizeof g) && !o.count && !o.draws);
    }
    initialize(&g, p);
    KiCombatHooks h = hooks(&g, p, &o, &ai, &raw);
    g.simulation.fighters[p].shadow_height_q8 = 952;
    g.combat.commands[p].queued_action = 0;
    /* Landing itself runs before BF0; sound observer for this test is omitted. */
    h.sound = NULL;
    KiRawActorPhaseResult r =
        ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(r.status == KI_RAW_ACTOR_COMPLETE && r.source_address == 0x88003854u && r.landed &&
           r.vm_calls == 2 && r.direct.status == KI_RAW_DIRECT_EMPTY);
    assert(g.combat.players[p].air == 1); /* No fabricated source store to evade admission. */
    initialize(&g, p);
    h = hooks(&g, p, &o, &ai, &raw);
    g.simulation.fighters[p].shadow_height_q8 = 952;
    g.simulation.fighters[p].animation =
        KI_ANIM_LANDING; /* Presentation cannot veto a reached source VM. */
    r = ki_combat_actor_phase_raw_state(&g.combat, &h, &g.simulation, p, &input, 0xbeef);
    assert(r.status == KI_RAW_ACTOR_COMPLETE && r.vm_calls == 2 && o.count == 3);
    initialize(&g, p);
    h = hooks(&g, p, &o, &ai, &raw);
    g.combat.players[p].script = 0xdeadbeefu;
    before = g;
    KiCombatVmResult missing;
    advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &input, true, NULL, &missing);
    before.combat.players[p].age += 1;
    before.combat.players[p].error = 0x880067a8u;
    assert(missing.status == KI_COMBAT_VM_STOPPED && missing.source_address == 0x880067a8u &&
           missing.read_address == 0xdeadbeefu && missing.local_cursor == 0xdeadbeefu &&
           missing.stored_script == 0xdeadbeefu);
    assert(
        !memcmp(&g, &before, sizeof g)); /* Unsupported raw read cannot fabricate idle/recovery. */
    initialize(&g, p);
    h = hooks(&g, p, &o, &ai, &raw);
    g.combat.players[p].script = 0x8806c2a7u; /* Retained forced opcode60 carrier, category>=64. */
    before = g;
    advance_fighter_script_entry(&g.combat, &h, &g.simulation, p, &input, true);
    before.combat.players[p].age += 1;
    before.combat.players[p].error = 0x880079f8u;
    assert(o.draws == 1 && !memcmp(&g, &before, sizeof g));
}

static void restore(unsigned p) {
    KiGame g, resumed;
    initialize(&g, p);
    uint8_t wire[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&resumed, wire, n));
    Observe x, y;
    KiCombatAiHintHooks ax, ay;
    KiCombatRawActorHooks rx, ry;
    KiCombatHooks hx = hooks(&g, p, &x, &ax, &rx), hy = hooks(&resumed, p, &y, &ay, &ry);
    KiInput input[2] = {{0}};
    assert(ki_combat_simulate_state_raw_actors(&g.combat, &hx, &g.simulation, input));
    assert(ki_combat_simulate_state_raw_actors(&resumed.combat, &hy, &resumed.simulation, input));
    assert(ki_game_save(&g, a, sizeof a) == n && ki_game_save(&resumed, b, sizeof b) == n &&
           !memcmp(a, b, n));
    assert(rx.results[p].status == ry.results[p].status &&
           rx.results[p].vm_calls == ry.results[p].vm_calls);
}

static void game_step(const uint8_t *bank, unsigned p) {
    KiGame g, resumed;
    initialize(&g, p);
    uint8_t wire[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&g, wire, sizeof wire);
    assert(n == 94912 && ki_game_load(&resumed, wire, n));
    Observe x, y;
    KiCombatAiHintHooks ax, ay;
    KiCombatRawActorHooks rx, ry;
    (void)hooks(&g, p, &x, &ax, &rx);
    (void)hooks(&resumed, p, &y, &ay, &ry);
    uint8_t raw[14] = {0};
    raw[p * 4] = 0x00;
    raw[p * 4 + 1] = 0x01;
    raw[p * 4 + 3] = 0x80; /* Full80000100, no edge synthesis. */
    raw[8 + p * 4 + 1] = 0x80;
    unsigned cursor = g.combat.input.cursor;
    assert(ki_game_step_raw_actors(&g, bank, g.simulation.tick, raw, NULL, NULL, NULL, sound, &x,
                                   &ax, &rx));
    assert(ki_game_step_raw_actors(&resumed, bank, resumed.simulation.tick, raw, NULL, NULL, NULL,
                                   sound, &y, &ay, &ry));
    assert(rx.results[p].status == KI_RAW_ACTOR_COMPLETE && rx.results[p].landed &&
           rx.results[p].vm_calls == 2);
    assert(g.combat.input.samples[p][cursor] == 0x80000100u);
    assert(g.combat.players[p].script == 0x8806cb3cu && g.combat.commands[p].action_tick == 0xbeef);
    assert(x.count == 2 && x.events[0] == 1 && x.events[1] == 3 && !x.draws);
    assert(ki_game_save(&g, a, sizeof a) == n && ki_game_save(&resumed, b, sizeof b) == n &&
           !memcmp(a, b, n));
    assert(rx.results[p].source_address == ry.results[p].source_address &&
           rx.results[p].direct.action == ry.results[p].direct.action);
}

static void arcade_sound(void *context, const KiSoundEvent *event) {
    Observe *o = context;
    if (event->side != o->player) {
        return;
    }
    if (event->value == 106 || event->value == 203) {
        assert(o->count < 2);
        assert(o->game->combat.commands[o->player].queued_action == (event->value == 106 ? 37 : 0));
        o->events[o->count++] = event->value;
    }
}

/* Normal Arcade uses legacy geometry with an empty raw slot mask. At 952
 * MAME runs the landing prefix while BF is pending. At 2049 it skips it. */
static void arcade_landing(const uint8_t *bank, unsigned p, int32_t height) {
    KiGame g;
    initialize(&g, p);
    g.combat.cpu_mask = 1u << p;
    KiFighter *fighter = &g.simulation.fighters[p];
    fighter->elevation_q8 = fighter->shadow_height_q8 = height + 2048;
    Observe o;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks actors;
    (void)hooks(&g, p, &o, &ai, &actors);
    actors = (KiCombatRawActorHooks){.geometry = KI_RAW_GEOMETRY_LEGACY};
    uint8_t raw[14] = {0};
    assert(ki_game_step_raw_actors(&g, bank, g.simulation.tick, raw, NULL, NULL, NULL, arcade_sound,
                                   &o, &ai, &actors));
    assert(o.count == (height <= 2048 ? 2 : 1) && o.events[o.count - 1] == 203);
    if (height <= 2048) {
        assert(o.events[0] == 106);
    }
    KiCombatState *state = &g.combat.players[p];
    assert(!state->error && !g.combat.commands[p].queued_action && state->action == 37);
    assert(state->script == 0x8806cb3cu && state->frame == 3 && state->timer_q8 == 1949);
    assert(fighter->shadow_height_q8 == height && fighter->reaction_landing == (height > 2048));
}

/* Headless v1.5d on stage 3, TJ versus Sabrewulf with P2 CPU ownership
 * enabled mid-bout. FA0C queued 32 at clock 0x260 and 26 at 0x326. Compare
 * the post-VM boundary at 03854, including base vs current group. */
static void arcade_direct(const uint8_t *bank, unsigned p, unsigned action) {
    KiGame g;
    initialize(&g, p);
    g.simulation.stage = KI1_STAGE_MOUNTAIN_TEMPLE;
    g.combat.cpu_mask = 1u << p;
    KiFighter *fighter = &g.simulation.fighters[p];
    fighter->reaction_landing = false;
    fighter->animation = KI_ANIM_IDLE;
    fighter->elevation_q8 = fighter->shadow_height_q8 = 0;
    g.combat.commands[p].queued_action = action;
    g.combat.players[p] = (KiCombatState){0};
    Observe o;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks actors;
    (void)hooks(&g, p, &o, &ai, &actors);
    actors = (KiCombatRawActorHooks){.geometry = KI_RAW_GEOMETRY_LEGACY};
    uint8_t raw[14] = {0};
    assert(ki_game_step_raw_actors(&g, bank, g.simulation.tick, raw, NULL, NULL, NULL, NULL, NULL,
                                   &ai, &actors));
    KiCombatState *state = &g.combat.players[p];
    assert(!state->error && !g.combat.commands[p].queued_action && state->action == action);
    assert(g.combat.base_group[p] == (action == 32 ? 0x43 : 0x53));
    assert(state->group == (action == 32 ? 0x43 : 2));
    assert(state->script == (action == 32 ? 0x8806c756u : 0x8806d47cu));
    assert(state->timer_q8 == 0x176 && state->flags == (action == 32 ? 6 : 4));
}

static void game_stop(const uint8_t *bank) {
    KiGame g, before;
    initialize(&g, 0);
    g.simulation.fighters[0].elevation_q8 = g.simulation.fighters[0].shadow_height_q8 = 0;
    g.simulation.fighters[0].velocity_y_q8 = -1536;
    g.simulation.fighters[0].character = KI_CHARACTER_COMBO; /* Reached unsupported jump table. */
    before = g;
    Observe x;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    (void)hooks(&g, 0, &x, &ai, &raw);
    uint8_t span[14] = {0x40};
    assert(!ki_game_step_raw_actors(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, sound, &x,
                                    &ai, &raw));
    assert(raw.results[0].status == KI_RAW_ACTOR_UNSUPPORTED &&
           raw.results[0].source_address == 0x88003350u);
    assert(g.combat.floor_refresh[0] == 20);
    assert(!raw.results[1].status && !x.count && !x.draws);
    assert(g.simulation.tick == before.simulation.tick && g.match_clock == before.match_clock &&
           g.clock_counter == before.clock_counter && g.clock_half == before.clock_half &&
           !memcmp(&g.hud, &before.hud, sizeof g.hud));
    assert(!memcmp(&g.combat.players[1], &before.combat.players[1], sizeof g.combat.players[1]));
    assert(g.combat.commands[0].queued_action == 37);
    assert(g.combat.input.cursor ==
           ((before.combat.input.cursor + 1) & 255)); /* Earlier history retained. */
}

static void game_frozen(const uint8_t *bank) {
    KiGame g, before;
    initialize(&g, 0);
    g.combat.freeze_ticks = 3;
    before = g;
    Observe x;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    (void)hooks(&g, 0, &x, &ai, &raw);
    uint8_t span[14] = {0};
    assert(!ki_game_step_raw_actors(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, sound, &x,
                                    &ai, &raw));
    assert(!memcmp(&g, &before, sizeof g)); /* Explicit unsupported precondition, before history. */
    assert(raw.results[0].status == KI_RAW_ACTOR_UNSUPPORTED &&
           raw.results[0].source_address == 0x88002a70u);
}

static void game_missing(const uint8_t *bank) {
    KiGame g, before;
    initialize(&g, 0);
    g.combat.round_ticks = g.combat.round_6229 = 111;
    g.combat.round_loser = 1;
    ++g.simulation.fighters[1].depth_q8; /* Reached61f4 cannot be supplied. */
    g.combat.commands[0].afterimage = 2;
    g.combat.commands[0].invulnerability = 7;
    before = g;
    KiWorkingInputGates gates = ki_game_working_input_gates(&g, 0);
    KiWorkingInputSelection selection = ki_combat_input_select_raw(&gates, 0);
    assert(selection.disposition == KI_WORKING_MISSING &&
           selection.missing == KI_WORKING_GATE_DISTANCE);
    Observe x;
    KiCombatAiHintHooks ai;
    KiCombatRawActorHooks raw;
    (void)hooks(&g, 0, &x, &ai, &raw);
    uint8_t span[14] = {0};
    assert(!ki_game_step_raw_actors(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, sound, &x,
                                    &ai, &raw));
    assert(raw.results[0].status == KI_RAW_ACTOR_UNSUPPORTED &&
           raw.results[0].source_address == selection.decision_address && !raw.results[1].status);
    assert(!x.count && !x.draws && g.simulation.tick == before.simulation.tick);
    for (unsigned p = 0; p < 2; ++p) {
        assert(g.simulation.fighters[p].elevation_q8 == before.simulation.fighters[p].elevation_q8);
        assert(g.simulation.fighters[p].velocity_y_q8 ==
               before.simulation.fighters[p].velocity_y_q8);
        assert(
            !memcmp(&g.combat.players[p], &before.combat.players[p], sizeof g.combat.players[p]));
    }
    assert(g.combat.commands[0].afterimage == 2 && g.combat.commands[0].invulnerability == 7 &&
           g.combat.commands[0].queued_action == 37);
    assert(!memcmp(&g.hud, &before.hud, sizeof g.hud) && g.match_clock == before.match_clock &&
           g.clock_counter == before.clock_counter && g.clock_half == before.clock_half);
    assert(g.combat.input.cursor == ((before.combat.input.cursor + 1) & 255));
}

/* Strengthened source-owner coverage: incoming34 is independent of all native
 * group/visual/base canaries. Existing accepted assertions above stay exact. */
static void explicit_vm_groups(const uint8_t *bank) {
    const uint8_t values[] = {0, 1, 127, 128, 255};
    unsigned cases = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned k = 0; k < 5; ++k) {
            for (unsigned game = 0; game < 2; ++game) {
                KiGame g, resumed;
                initialize(&g, p);
                g.combat.players[p].group = 0xabcd0000u | (values[k] ^ 255u);
                g.simulation.fighters[p].motion_group = 125;
                g.combat.base_group[p] = 126;
                uint8_t before[KI_GAME_STATE_CAPACITY], a[KI_GAME_STATE_CAPACITY],
                    b[KI_GAME_STATE_CAPACITY];
                size_t n = ki_game_save(&g, before, sizeof before);
                assert(n == 94912 && ki_game_load(&resumed, before, n));
                Observe x, y;
                KiCombatAiHintHooks ax, ay;
                KiCombatRawActorHooks rx, ry;
                KiCombatHooks hx = hooks(&g, p, &x, &ax, &rx),
                              hy = hooks(&resumed, p, &y, &ay, &ry);
                x.incoming_vm_group34 = y.incoming_vm_group34 = values[k];
                if (game) {
                    uint8_t span[14] = {0};
                    span[p * 4 + 1] = 1;
                    span[p * 4 + 3] = 128;
                    span[8 + p * 4 + 1] = 128;
                    assert(ki_game_step_raw_actors(&g, bank, g.simulation.tick, span, NULL, NULL,
                                                   NULL, sound, &x, &ax, &rx));
                    assert(ki_game_step_raw_actors(&resumed, bank, resumed.simulation.tick, span,
                                                   NULL, NULL, NULL, sound, &y, &ay, &ry));
                } else {
                    KiInput input[2] = {{0}};
                    assert(
                        ki_combat_simulate_state_raw_actors(&g.combat, &hx, &g.simulation, input));
                    assert(ki_combat_simulate_state_raw_actors(&resumed.combat, &hy,
                                                               &resumed.simulation, input));
                }
                assert(x.vm_group_reads == 1 && y.vm_group_reads == 1 &&
                       rx.results[p].status == KI_RAW_ACTOR_COMPLETE &&
                       ry.results[p].status == KI_RAW_ACTOR_COMPLETE &&
                       rx.results[p].vm_calls == 2 && ry.results[p].vm_calls == 2 &&
                       g.combat.guards[p].block_group == values[k] &&
                       !g.combat.guards[p].block_script && g.combat.players[p].group == 69 &&
                       g.combat.players[p].script == 0x8806cb3cu &&
                       g.combat.players[p].frame == 3 && g.combat.players[p].flags == 4);
                assert(ki_game_save(&g, a, sizeof a) == n &&
                       ki_game_save(&resumed, b, sizeof b) == n && !memcmp(a, b, n));
                ++cases;
            }
        }
    }
    assert(cases == 20);
    puts("PASS20explicit conditionedraw34 direct/Gameforward "
         "nonzero/canaries/phase/readcount/codec/rebound cases; no naturalgroupgetter");
}

/* Combo's blocked low strike reaches opcode 42 with the block bit already set.
 * A later block takes the actor branch instead and preserves the saved byte. */
static void native_guard(unsigned p) {
    for (unsigned blocked = 0; blocked < 2; ++blocked) {
        KiGame g;
        initialize(&g, 1 - p);
        KiCombatState *state = &g.combat.players[p];
        KiGuardState *guard = &g.combat.guards[p];
        state->script = 0x88047ef8u;
        state->flags = blocked ? 0x45 : 5;
        state->group = 0x113;
        state->active = true;
        KiInput input = {0};
        advance_fighter_script(&g.combat, NULL, &g.simulation, p, &input);
        assert(!state->error);
        if (blocked) {
            assert(!guard->block_group && !guard->block_script && state->script == 0x88047f26u);
        } else {
            assert(guard->block_group == 0x13 && guard->block_script);
            unsigned target = guard->block_script;
            state->flags = 0x45;
            state->group = 0x212;
            assert(!actor_block_branch(state, guard));
            state->group = 0x213;
            assert(actor_block_branch(state, guard));
            assert(state->script == target && !state->timer_q8 && !guard->block_script &&
                   guard->block_group == 0x13);
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long bytes = ftell(file);
    assert(bytes > 0);
    rewind(file);
    uint8_t *bank = malloc((size_t)bytes);
    assert(bank && fread(bank, 1, (size_t)bytes, file) == (size_t)bytes);
    fclose(file);
    for (unsigned p = 0; p < 2; ++p) {
        native_guard(p);
        actual(p);
        unsupported(p);
        restore(p);
    }
    for (unsigned p = 0; p < 2; ++p) {
        game_step(bank, p);
        arcade_landing(bank, p, 952);
        arcade_landing(bank, p, 2048);
        arcade_landing(bank, p, 2049);
        arcade_direct(bank, p, 32);
        arcade_direct(bank, p, 26);
    }
    game_stop(bank);
    game_missing(bank);
    game_frozen(bank);
    explicit_vm_groups(bank);
    free(bank);
    puts("PASS raw landing-before-BF phase both slots/source-order events/VM calls/metadata/stop "
         "domains/codec; SOURCE-CONDITIONED");
    return 0;
}
