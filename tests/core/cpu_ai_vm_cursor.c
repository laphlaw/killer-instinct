/* Bounded original-reference regression; synthetic controls are labeled. */
#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>

static void original_cases(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned slot, native, pc, timer, stop, expected, frame, newtimer, group, c0;
    char name[80];
    unsigned n = 0;
    while (fscanf(f, "%79s %x %x %x %x %x %x %x %x %x %x", name, &slot, &native, &pc, &timer, &stop,
                  &expected, &frame, &newtimer, &group, &c0) == 11) {
        KiGame g;
        assert(ki_game_reset_players(&g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
        g.simulation.fighters[slot].character = native;
        g.hud.players[slot].character = native;
        if (stop == 0x88006a74u) {
            g.simulation.stage = 1;
        }
        g.simulation.fighters[slot].script_rate = 320;
        g.combat.players[slot] =
            (KiCombatState){.script = pc, .timer_q8 = (int)timer, .frame = 9, .active = 1};
        g.combat.commands[slot].attack = 37;
        KiCombatHooks hooks = {0};
        KiInput input = {0};
        advance_fighter_script_entry(&g.combat, &hooks, &g.simulation, slot, &input, true);
        printf("%s %X %08X %08X %08X %08X %08X\n", name, slot, pc, expected,
               g.combat.players[slot].script, g.combat.players[slot].error,
               (uint32_t)g.combat.players[slot].timer_q8);
        if (stop == 0x880067ecu && !strcmp(name, "frame_complete")) {
            assert(g.combat.players[slot].script == expected);
        } else {
            assert(g.combat.players[slot].script == expected);
            if (stop != 0x880067ecu) {
                assert(g.combat.players[slot].error == stop);
            }
        }
        assert(g.combat.players[slot].frame == frame &&
               (uint32_t)g.combat.players[slot].timer_q8 == newtimer &&
               g.combat.players[slot].group == group);
        if (!strcmp(name, "opcode20_halt")) {
            assert(g.combat.commands[slot].attack == c0);
        } else {
            assert(g.combat.commands[slot].attack == c0);
        }
        ++n;
    }
    assert(feof(f) && fclose(f) == 0 && n == 12);
}

typedef struct {
    KiGame *game;
    unsigned slot, n, draws;
    uint32_t missing, read[40], initial, expected;
    uint8_t logical49;
    bool fail_draw;
} Reads;

static bool read_byte(void *v, uint32_t a, uint8_t *b) {
    Reads *r = v;
    assert(r->n < 40);
    r->read[r->n++] = a;
    if (a == r->missing) {
        *b = 0xee;
        return false;
    }
    if (a == 0x49) {
        *b = r->logical49;
        return true;
    }
    return vm_read_byte(NULL, a, b) || ki_cpu_ai_data_read_byte(NULL, a, b);
}

static bool random_word(void *v, uint32_t *b) {
    Reads *r = v;
    assert(r->game->combat.players[r->slot].script == r->expected);
    ++r->draws;
    *b = 0xdeadbeef;
    return !r->fail_draw;
}

static void init(KiGame *g, unsigned p, unsigned c, uint32_t pc) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : c, p ? c : KI_CHARACTER_FULGORE, 0));
    g->simulation.fighters[p].character = c;
    g->simulation.fighters[p].script_rate = 320;
    g->combat.players[p] = (KiCombatState){.script = pc, .frame = 9, .active = 1};
    g->combat.commands[p].attack = 37;
}

static KiCombatVmResult run(KiGame *g, unsigned p, const KiCombatHooks *h, Reads *r) {
    KiCombatVmResult x;
    KiCombatVmReadContext c = {read_byte, r};
    KiInput i = {0};
    advance_fighter_script_run(&g->combat, h, &g->simulation, p, &i, true, &c, &x);
    return x;
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void retry(KiGame *g, unsigned p, const KiCombatHooks *h, Reads *r) {
    KiGame before = *g, loaded;
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(g, wire, sizeof wire);
    assert(n && ki_game_load(&loaded, wire, n));
    unsigned reads = r->n, draws = r->draws;
    KiCombatVmResult a = run(g, p, h, r), b = run(&loaded, p, h, r);
    assert(a.status == KI_COMBAT_VM_LATCHED && b.status == KI_COMBAT_VM_LATCHED && r->n == reads &&
           r->draws == draws);
    same(g, &before);
    same(&loaded, &before);
}

static void matrix(unsigned p) {
    KiGame g;
    KiCombatVmResult x;
    Reads r = {0};
    const uint32_t starts[] = {0x88047b4au, 0x88047b4au, 0x88047b4au, 0x88047b4au};
    const uint32_t missing[] = {0x88047b4au, 0x88047b4bu, 0x88047b4cu, 0x88047b4du};
    const uint32_t stops[] = {0x880067a8u, 0x880067acu, 0x8800681cu, 0x88006820u};
    for (unsigned k = 0; k < 4; ++k) {
        init(&g, p, 0, starts[k]);
        r = (Reads){.game = &g, .slot = p, .missing = missing[k]};
        x = run(&g, p, NULL, &r);
        assert(x.status == KI_COMBAT_VM_STOPPED && x.source_address == stops[k] &&
               x.read_address == missing[k] && x.local_cursor == starts[k] &&
               x.stored_script == starts[k] && g.combat.commands[p].attack == 37 && r.n == k + 1);
        retry(&g, p, NULL, &r);
    }
    for (unsigned rate = 0; rate < 3; ++rate) {
        init(&g, p, 9, 0x8804dbce);
        g.simulation.fighters[p].script_rate = rate == 0 ? 0 : rate == 1 ? 0xffff : 0x8000;
        r = (Reads){.game = &g, .slot = p};
        x = run(&g, p, NULL, &r);
        assert(x.source_address == 0x880067c4u && x.local_cursor == 0x8804dbd0 &&
               x.stored_script == 0x8804dbce && g.combat.players[p].frame == 9 &&
               !g.combat.players[p].timer_q8);
        retry(&g, p, NULL, &r);
    }
    /* Qualified opcode41 masks precede the reached operand2 read failure. */
    init(&g, p, 1, 0x880618a0);
    uint8_t locks[4] = {0};
    KiCombatHooks h = {.finishing_locks = locks};
    r = (Reads){.game = &g, .slot = p, .missing = 0x880618a2};
    x = run(&g, p, &h, &r);
    assert(x.source_address == 0x88007570 && g.simulation.fighters[p].action_mask == 63 &&
           g.simulation.fighters[p].command_mask == 63 && x.stored_script == 0x880618a0);
    retry(&g, p, &h, &r);
    /* Actual Spinal opcode53 continues in the old bank after identity changes. */
    init(&g, p, 9, 0x8804fcf2);
    g.simulation.fighters[1 - p].character = 1;
    g.combat.players[p].flags = 16;
    g.combat.commands[p].received_metadata = 1;
    g.combat.commands[p].body_palette = 7;
    g.combat.commands[1 - p].body_palette = 9;
    r = (Reads){.game = &g, .slot = p};
    x = run(&g, p, NULL, &r);
    assert(x.status == KI_COMBAT_VM_RETURNED && x.stored_script == 0x8804fcf2 &&
           x.local_cursor == 0x8804fcf6 && g.simulation.fighters[p].character == 1 &&
           g.combat.commands[p].morph_character == 3 && g.combat.commands[p].morph_palette == 7 &&
           g.combat.commands[p].body_palette == 137 && !g.combat.players[p].timer_q8 && r.n == 6);
    /* Source opcode54 restores identity/action via3838 and never consumes old nextframe. */
    init(&g, p, 1, 0x8804f7d0);
    g.combat.commands[p].morph_character = 3;
    g.combat.commands[p].morph_palette = 7;
    r = (Reads){.game = &g, .slot = p};
    x = run(&g, p, NULL, &r);
    assert(x.status == KI_COMBAT_VM_HANDOFF && x.source_address == 0x88003838 && r.n == 3 &&
           g.simulation.fighters[p].character == 9 && g.combat.commands[p].body_palette == 7 &&
           !g.combat.commands[p].morph_character && g.combat.players[p].script != 0x8804f7d0 &&
           g.combat.players[p].script != 0x8804f7d4);
    /* Source0 consumes no operand2/3, and logical49 is explicit, never guessed17. */
    init(&g, p, 9, 0x8804fcf6);
    g.combat.finishing.result_ticks = 1;
    g.combat.finishing.owner = p + 16;
    r = (Reads){.game = &g, .slot = p, .logical49 = 1};
    x = run(&g, p, NULL, &r);
    assert(x.status == KI_COMBAT_VM_RETURNED && g.combat.players[p].timer_q8 == 1792 && r.n == 3 &&
           r.read[2] == 0x49 && x.stored_script == 0x8804fcf6);
    init(&g, p, 9, 0x8804fcf6);
    g.simulation.fighters[p].recovery_protection = 99;
    r = (Reads){.game = &g, .slot = p};
    x = run(&g, p, NULL, &r);
    assert(x.source_address == 0x880066f8 && !g.simulation.fighters[p].recovery_protection &&
           x.stored_script == 0x8804fcf6 && r.n == 3);
    retry(&g, p, NULL, &r);
    /* Actual Jago SB8E→opcode60. Callback must see stored20 at prefix, not local drawPC. */
    init(&g, p, 3, 0x88041f70);
    ki_cpu_ai_hints_initialize(&g.cpu_ai_state.hints, 20);
    r = (Reads){.game = &g, .slot = p, .expected = 0x88041f70, .fail_draw = true};
    KiCombatAiHintHooks ai = {.shared = &g.cpu_ai_state.hints,
                              .random_context = &r,
                              .random_checked = random_word,
                              .action_checked = ki_cpu_ai_hint_action_to_checked,
                              .opcode60_checked = ki_cpu_ai_hint_opcode60_checked,
                              .read_byte = ki_cpu_ai_data_read_byte};
    h = (KiCombatHooks){.ai_hints = &ai};
    x = run(&g, p, &h, &r);
    assert(x.source_address == 0x880079bc && x.local_cursor == 0x88041f74 &&
           x.stored_script == 0x88041f70 && r.draws == 1 && r.n == 6);
    retry(&g, p, &h, &r);
    /* Same original prefix: successful draw then unavailable operand stops79C4 without publishing
     * hint. */
    init(&g, p, 3, 0x88041f70);
    ki_cpu_ai_hints_initialize(&g.cpu_ai_state.hints, 20);
    r = (Reads){.game = &g, .slot = p, .expected = 0x88041f70, .missing = 0x88041f76};
    ai.shared = &g.cpu_ai_state.hints;
    ai.random_context = &r;
    h.ai_hints = &ai;
    KiCpuAiHints before_hints = g.cpu_ai_state.hints;
    KiCpuAiHint before_hint = g.combat.ai_actors[1 - p].hint;
    x = run(&g, p, &h, &r);
    assert(x.source_address == 0x880079c4 && x.read_address == 0x88041f76 &&
           x.local_cursor == 0x88041f74 && x.stored_script == 0x88041f70 && r.draws == 1 &&
           r.n == 7 && !memcmp(&before_hints, &g.cpu_ai_state.hints, sizeof before_hints) &&
           !memcmp(&before_hint, &g.combat.ai_actors[1 - p].hint, sizeof before_hint));
    retry(&g, p, &h, &r);
    puts("VM_CURSOR bounded reads/div/morph0holds/54handoff/callback20/retrycodec passed");
}

static void no_order(void *v, unsigned p, unsigned f) {
    (void)v;
    (void)p;
    (void)f;
}

static uint32_t unused_random(void *v) {
    (void)v;
    assert(0);
    return 0;
}

static void outer(unsigned p) {
    for (unsigned kind = 0; kind < 2; ++kind) {
        KiGame g, before, stopped, loaded;
        init(&g, p, kind ? 9 : 0, kind ? 0x8804dbce : 0x88040000);
        g.combat.round_ticks = 33;
        g.combat.announcer.music_flags = 15;
        for (unsigned i = 0; i < 2; ++i) {
            g.simulation.fighters[i].motion_controls = false;
            g.simulation.fighters[i].combat_lock = true;
            g.simulation.fighters[i].elevation_q8 = g.simulation.fighters[i].shadow_height_q8 =
                5000;
            g.simulation.fighters[i].velocity_y_q8 = g.simulation.fighters[i].gravity = 0;
            if (i != p) {
                g.combat.players[i].active = 0;
                g.combat.players[i].timer_q8 = 65536;
            }
        }
        if (kind) {
            g.simulation.fighters[p].script_rate = 0;
        }
        before = g;
        KiCombatAiHintHooks ai = {.shared = &g.cpu_ai_state.hints,
                                  .random = unused_random,
                                  .action = ki_cpu_ai_hint_action_to,
                                  .opcode60 = ki_cpu_ai_hint_opcode60,
                                  .read_byte = ki_cpu_ai_data_read_byte};
        KiCombatRawActorHooks raw = {.slots = 1u << p, .frame_clock = 0xbeef};
        uint8_t input[14] = {0};
        uint32_t source = kind ? 0x880067c4u : 0x880067a8u;
        assert(!ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input, NULL, NULL, NULL, NULL,
                                        NULL, &ai, &raw));
        assert(raw.results[p].source_address == source && raw.results[p].vm_error == source &&
               raw.results[p].vm_calls == 1 &&
               g.combat.players[p].script == before.combat.players[p].script &&
               g.simulation.tick == before.simulation.tick &&
               !memcmp(&g.hud, &before.hud, sizeof g.hud));
        assert(g.simulation.fighters[p].x_q8 == before.simulation.fighters[p].x_q8 &&
               g.simulation.fighters[p].elevation_q8 == before.simulation.fighters[p].elevation_q8);
        stopped = g;
        uint8_t wire[KI_GAME_STATE_CAPACITY];
        size_t n = ki_game_save(&g, wire, sizeof wire);
        assert(n && ki_game_load(&loaded, wire, n));
        ai.shared = &loaded.cpu_ai_state.hints;
        assert(!ki_game_step_raw_actors(&loaded, NULL, loaded.simulation.tick, input, NULL, NULL,
                                        NULL, NULL, NULL, &ai, &raw));
        assert(raw.results[p].source_address == source && !raw.results[p].vm_calls &&
               loaded.combat.players[p].age == stopped.combat.players[p].age &&
               !memcmp(&loaded.simulation.fighters[p], &stopped.simulation.fighters[p],
                       sizeof(KiFighter)));
        KiCombatHooks hooks = {.ai_hints = &ai, .raw_actors = &raw, .order = no_order};
        KiInput zero = {0};
        loaded.combat.players[p].error = 0x1234;
        KiRawActorPhaseResult r = ki_combat_actor_phase_raw_state(
            &loaded.combat, &hooks, &loaded.simulation, p, &zero, 0xbeef);
        assert(r.source_address == 0x88006670 && r.vm_error == 0x1234);
    }
    puts("VM_CURSOR actual raw_phase/game first_stop and restored_retry beforephysics "
         "unrelated1234 preserved passed");
}

typedef struct {
    uint32_t start;
    unsigned opcode, offset;
} Domain;

static bool domain_read(void *v, uint32_t a, uint8_t *b) {
    Domain *d = v;
    if (a >= d->start && a < d->start + 4) {
        const uint8_t bytes[4] = {0, (uint8_t)d->opcode, (uint8_t)d->offset, 0};
        *b = bytes[a - d->start];
        return true;
    }
    return vm_read_byte(NULL, a, b);
}

static void domains(void) {
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned k = 0; k < 4; ++k) {
            const unsigned ops[] = {1, 18, 43, 47};
            const uint32_t stops[] = {0x8800682c, 0x88006d30, 0x88007654, 0x88007784};
            KiGame g;
            init(&g, p, 0, 0x88047b4a);
            KiGame before = g;
            Domain d = {0x88047b4a, ops[k], 0x21};
            KiCombatVmReadContext c = {domain_read, &d};
            KiCombatVmResult r;
            KiInput input = {0};
            advance_fighter_script_run(&g.combat, NULL, &g.simulation, p, &input, true, &c, &r);
            assert(r.source_address == stops[k] && r.local_cursor == d.start &&
                   r.stored_script == d.start &&
                   g.combat.players[p].script == before.combat.players[p].script &&
                   g.combat.players[1 - p].script == before.combat.players[1 - p].script &&
                   g.combat.commands[p].attack == 37);
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g;
        init(&g, p, 9, 0x8804fcf6);
        g.combat.finishing.result_ticks = 1;
        g.combat.finishing.owner = p + 16;
        g.simulation.fighters[p].recovery_protection = 23;
        KiInput i = {0};
        KiCombatVmResult r;
        advance_fighter_script_run(&g.combat, NULL, &g.simulation, p, &i, true, NULL, &r);
        assert(r.source_address == 0x8800669c && r.read_address == 0x49 &&
               r.stored_script == 0x8804fcf6 &&
               g.simulation.fighters[p].recovery_protection == 23 && !g.combat.players[p].timer_q8);
    }
    puts("VM_CURSOR synthetic dynamic20 overlap controls stop before store/read; not immutable "
         "program reachability passed");
}

typedef struct {
    KiGame *game;
    unsigned slot, calls;
    uint8_t value, observed_a5;
    bool fail;
} Logical49;

static bool logical49(void *v, uint8_t *out) {
    Logical49 *r = v;
    assert(r->game->combat.players[r->slot].script == 0x8804fcf6u);
    r->observed_a5 = r->game->simulation.fighters[r->slot].recovery_protection;
    ++r->calls;
    *out = r->fail ? 0xee : r->value;
    return !r->fail;
}

static void public49(unsigned p) {
    KiGame g;
    init(&g, p, KI_CHARACTER_SPINAL, 0x8804fcf6u);
    g.combat.players[p].flags = 16;
    g.combat.commands[p].received_metadata = 1;
    g.simulation.fighters[p].recovery_protection = 23;
    Logical49 r = {.game = &g, .slot = p, .value = 0};
    KiCombatHooks h = {.read_logical49 = logical49, .read_logical49_context = &r};
    KiCombatVmResult result;
    KiInput zero = {0};
    advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &zero, true, NULL, &result);
    assert(result.status == KI_COMBAT_VM_RETURNED && result.reads_qualified && r.calls == 1 &&
           result.stored_script == 0x8804fcf6u && result.local_cursor == 0x8804fcf6u &&
           !g.combat.players[p].timer_q8 && g.simulation.fighters[p].recovery_protection == 23);
    r.fail = true;
    advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &zero, true, NULL, &result);
    assert(result.status == KI_COMBAT_VM_STOPPED && result.source_address == 0x8800669cu &&
           result.read_address == 0x49 && r.calls == 2 &&
           g.simulation.fighters[p].recovery_protection == 23);
    advance_fighter_script_run(&g.combat, &h, &g.simulation, p, &zero, true, NULL, &result);
    assert(result.status == KI_COMBAT_VM_LATCHED && r.calls == 2);
    /* Actual Game adapter: typed borrow survives per-call forwarding, never codec. */
    init(&g, p, KI_CHARACTER_SPINAL, 0x8804fcf6u);
    g.combat.round_ticks = 33;
    g.combat.announcer.music_flags = 15;
    for (unsigned i = 0; i < 2; ++i) {
        g.simulation.fighters[i].motion_controls = false;
        g.simulation.fighters[i].combat_lock = true;
        g.simulation.fighters[i].elevation_q8 = g.simulation.fighters[i].shadow_height_q8 = 5000;
        g.simulation.fighters[i].velocity_y_q8 = g.simulation.fighters[i].gravity = 0;
        if (i != p) {
            g.combat.players[i].active = 0;
            g.combat.players[i].timer_q8 = 65536;
        }
    }
    /* The physical prefix can clear received metadata before VM entry. Use
     * the source's earlier result-hold branch for this whole-Game forwarding test. */
    g.combat.players[p].flags = 4;
    g.combat.finishing.result_ticks = 120;
    g.combat.finishing.owner = p + 16;
    r = (Logical49){.game = &g, .slot = p, .value = 1};
    KiCombatAiHintHooks ai = {.shared = &g.cpu_ai_state.hints,
                              .random = unused_random,
                              .action = ki_cpu_ai_hint_action_to,
                              .opcode60 = ki_cpu_ai_hint_opcode60,
                              .read_byte = ki_cpu_ai_data_read_byte};
    KiCombatRawActorHooks raw = {.slots = 1u << p,
                                 .frame_clock = 0xbeef,
                                 .read_logical49 = logical49,
                                 .read_logical49_context = &r};
    uint8_t input[14] = {0};
    KiGame pre_game = g;
    bool game_ok = ki_game_step_raw_actors(&g, NULL, g.simulation.tick, input, NULL, NULL, NULL,
                                           NULL, NULL, &ai, &raw);
    if (!game_ok) {
        fprintf(stderr, "PUBLIC49 p=%u source=%08x vmerr=%08x calls=%u reads=%u flags=%x pc=%08x\n",
                p, raw.results[p].source_address, raw.results[p].vm_error, raw.results[p].vm_calls,
                r.calls, g.combat.players[p].flags, g.combat.players[p].script);
    }
    assert(game_ok);
    assert(r.calls == 1 && raw.results[p].vm_calls == 1 &&
           raw.results[p].vm.status == KI_COMBAT_VM_RETURNED && raw.results[p].vm.reads_qualified &&
           raw.results[p].vm.stored_script == 0x8804fcf6u);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    size_t bytes = ki_game_save(&pre_game, wire, sizeof wire);
    KiGame loaded;
    assert(bytes && ki_game_load(&loaded, wire, bytes));
    ai.shared = &loaded.cpu_ai_state.hints;
    r = (Logical49){.game = &loaded, .slot = p, .value = 1, .fail = true};
    raw.read_logical49_context = &r;
    assert(!ki_game_step_raw_actors(&loaded, NULL, loaded.simulation.tick, input, NULL, NULL, NULL,
                                    NULL, NULL, &ai, &raw));
    assert(
        r.calls == 1 && raw.results[p].source_address == 0x8800669cu &&
        raw.results[p].vm.source_address == 0x8800669cu && raw.results[p].vm.read_address == 0x49 &&
        raw.results[p].vm.status == KI_COMBAT_VM_STOPPED &&
        raw.results[p].vm.stored_script == 0x8804fcf6u &&
        loaded.simulation.fighters[p].recovery_protection == r.observed_a5 &&
        loaded.simulation.tick == pre_game.simulation.tick && loaded.hud.tick == pre_game.hud.tick);
    bytes = ki_game_save(&loaded, wire, sizeof wire);
    assert(bytes);
    KiGame stopped = loaded;
    assert(ki_game_load(&loaded, wire, bytes));
    same(&loaded, &stopped);
    ai.shared = &loaded.cpu_ai_state.hints;
    r.fail = false;
    assert(!ki_game_step_raw_actors(&loaded, NULL, loaded.simulation.tick, input, NULL, NULL, NULL,
                                    NULL, NULL, &ai, &raw));
    assert(r.calls == 1 && raw.results[p].vm_calls == 0 &&
           raw.results[p].vm.status == KI_COMBAT_VM_UNRUN &&
           raw.results[p].source_address == 0x8800669cu);
    /* This intentionally invalid whole-tick retry still publishes history before
     * actor admission (game.h contract). The selected body cannot retry its read. */
    assert(loaded.combat.input.cursor == ((stopped.combat.input.cursor + 1) & 255u));
    assert(!memcmp(&loaded.combat.players[p], &stopped.combat.players[p], sizeof(KiCombatState)) &&
           !memcmp(&loaded.simulation.fighters[p], &stopped.simulation.fighters[p],
                   sizeof(KiFighter)) &&
           !memcmp(&loaded.hud, &stopped.hud, sizeof(KiHudState)) &&
           loaded.simulation.tick == stopped.simulation.tick);
}

static bool limit_read(void *v, uint32_t a, uint8_t *out) {
    unsigned *reads = v;
    ++*reads;
    const uint8_t bytes[4] = {0, 18, 0xc0, 37};
    *out = bytes[(a - 0x88047b4au) & 3u];
    return true;
}

static void resource_limit(void) {
    /* Synthetic128-opcode stream tests the existing native safety bound's
     * transient diagnostic, not an original instruction limit or reachable bank. */
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g;
        init(&g, p, 0, 0x88047b4au);
        unsigned reads = 0;
        KiCombatVmReadContext c = {limit_read, &reads};
        KiCombatVmResult r;
        KiInput input = {0};
        advance_fighter_script_run(&g.combat, NULL, &g.simulation, p, &input, true, &c, &r);
        assert(reads == 512 && r.status == KI_COMBAT_VM_STOPPED && r.source_address == UINT32_MAX &&
               !r.read_address && r.reads_qualified && r.local_cursor == 0x88047d4au &&
               r.stored_script == 0x88047b4au && g.combat.players[p].error == UINT32_MAX);
    }
}

typedef struct {
    unsigned opcode, fail, reads;
} RateCase;

static bool rate_operand(void *ctx, uint32_t address, uint8_t *out) {
    RateCase *c = ctx;
    uint32_t off = address - 0x88047b4au;
    assert(off < 6);
    ++c->reads;
    if (c->fail && off == c->fail) {
        return false;
    }
    const uint8_t code[] = {0, c->opcode, 128, 127, 0, 20};
    *out = code[off];
    return true;
}

static void rates(unsigned p, unsigned op, unsigned flag, unsigned fail) {
    KiGame g;
    init(&g, p, 0, 0x88047b4au);
    g.combat.players[p].flags = flag;
    for (unsigned i = 0; i < 2; ++i) {
        g.combat.base_rate[i] = 0xfff00060u + i;
        g.simulation.fighters[i].motion_rate = 200 + i;
        g.simulation.fighters[i].script_rate = 300 + i;
    }
    RateCase c = {op, fail, 0};
    KiCombatVmReadContext read = {rate_operand, &c};
    KiCombatVmResult r;
    KiInput input = {0};
    advance_fighter_script_run(&g.combat, NULL, &g.simulation, p, &input, true, &read, &r);
    bool skip = !flag && (op == 29 || op == 30 || op == 32);
    bool pair = op == 31 || op == 32;
    bool current = op == 28 || op == 30;
    bool stop = !skip && fail;
    assert(r.reads_qualified && c.reads == (skip ? 4 : stop ? fail + 1 : 6));
    if (stop) {
        assert(r.status == KI_COMBAT_VM_STOPPED && r.read_address == 0x88047b4au + fail);
        assert(r.local_cursor == 0x88047b4au && r.stored_script == r.local_cursor);
        unsigned pc = pair      ? (fail == 2 ? 0x880073e8u : 0x880073ecu)
                      : current ? (fail == 2 ? 0x880073b0u : 0x880073bcu)
                                : (fail == 2 ? 0x8800737cu : 0x8800738cu);
        assert(r.source_address == pc);
    } else {
        assert(r.status == KI_COMBAT_VM_RETURNED && !r.stored_script);
    }
    for (unsigned i = 0; i < 2; ++i) {
        bool write = !skip && (pair || i == p);
        unsigned motion =
            write && (!stop || (!pair && fail == 3)) ? (current ? 72 : 65504) + i : 200 + i;
        unsigned script = write && !stop ? (current ? 427 + i : 111) : 300 + i;
        assert(g.simulation.fighters[i].motion_rate == motion);
        assert(g.simulation.fighters[i].script_rate == script);
        assert(g.combat.base_rate[i] == 0xfff00060u + i);
    }
}

/* Synthetic opcode 84 after a short frame. A hold leaves +20 at the
 * last frame's successor, even when setup instructions precede the wait. */
typedef struct {
    unsigned reads, fail, id;
} AirWait;

static bool air_operand(void *context, uint32_t address, uint8_t *value) {
    AirWait *test = context;
    const uint32_t start = 0x88047b4au;
    const uint8_t code[] = {3, 1, 0, 18, 0xaa, 7, 0, 84, 24, 60, 4, 2};
    unsigned pos = test->reads++;
    if (pos < 8) {
        assert(address == start + pos);
    } else if (pos == 8) {
        assert(address == start + 9);
    } else if (pos == 9 && address == 0x88033ec1u + test->id) {
        *value = 31;
        return test->fail != pos;
    } else if (pos != 10 || address != start + 8) {
        assert(address == start + 10 || address == start + 11);
    }
    if (test->fail && pos == test->fail) {
        return false;
    }
    *value = code[address - start];
    return true;
}

static void air_wait(unsigned p, unsigned variant, unsigned fail) {
    KiGame g;
    init(&g, p, KI_CHARACTER_SPINAL, 0x88047b4au);
    KiFighter *self = &g.simulation.fighters[p];
    KiFighter *other = &g.simulation.fighters[1 - p];
    self->shadow_height_q8 = (60 << 8) + (variant == 1);
    self->velocity_y_q8 = variant == 2 ? 0 : 1;
    self->facing = p ? -1 : 1;
    self->velocity_x_q8 = variant == 3 ? 0 : -self->facing;
    other->shadow_height_q8 = variant == 4;
    g.simulation.separation_distance_q8 = (56 << 8) - (variant != 5);
    AirWait test = {.id = ki_character_original(other->character), .fail = fail};
    KiCombatVmReadContext read = {air_operand, &test};
    KiCombatVmResult r;
    KiInput input = {0};
    advance_fighter_script_run(&g.combat, NULL, &g.simulation, p, &input, true, &read, &r);
    assert(r.reads_qualified && g.combat.commands[p].priority == 7);
    if (fail) {
        assert(test.reads == fail + 1 && r.status == KI_COMBAT_VM_STOPPED);
        assert(r.source_address == (fail == 8   ? 0x88008130u
                                    : fail == 9 ? 0x8800819cu
                                                : 0x880081a8u));
    } else {
        assert(r.status == KI_COMBAT_VM_RETURNED);
        assert(test.reads == (variant == 5 ? 13 : 11));
        if (!variant) {
            assert(!g.combat.players[p].timer_q8);
        }
    }
    assert(r.stored_script == (variant ? 0x88047b56u : 0x88047b4cu));
    assert(r.local_cursor == (variant ? 0x88047b56u : 0x88047b50u));
    assert(g.combat.players[p].frame == (variant ? 4 : 3));
}

int main(int argc, char **argv) {
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned variant = 0; variant <= 5; ++variant) {
            air_wait(p, variant, 0);
        }
        for (unsigned fail = 8; fail <= 10; ++fail) {
            air_wait(p, 0, fail);
        }
        for (unsigned op = 27; op <= 32; ++op) {
            for (unsigned flag = 0; flag <= 64; flag += 64) {
                for (unsigned fail = 0; fail <= 3; ++fail) {
                    if (fail != 1) {
                        rates(p, op, flag, fail);
                    }
                }
            }
        }
    }
    assert(argc == 2);
    original_cases(argv[1]);
    matrix(0);
    matrix(1);
    outer(0);
    outer(1);
    domains();
    public49(0);
    public49(1);
    resource_limit();
    puts("VM_CURSOR source-backed stored20/localA1, checked reads, typed49/Game, codec and outer "
         "stops PASS; generic reads/helper semantics remain open");
    return 0;
}
