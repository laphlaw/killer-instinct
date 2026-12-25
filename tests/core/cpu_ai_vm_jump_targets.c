#include "core/game/game.h"
#include "core/ai/cpu_ai_data.h"
#include "core/combat/combat.c"
#include <stdio.h>

typedef struct {
    KiGame *g;
    unsigned p, op, n, target_seen;
    uint32_t pc, ptr, target, missing, addresses[256], override_word;
    bool override;
} Reader;

static bool read_script(void *v, uint32_t address, uint8_t *out) {
    Reader *r = v;
    assert(r->n < 256);
    r->addresses[r->n++] = address;
    if (address >= r->ptr && address - r->ptr < 4) {
        assert(r->g->combat.players[r->p].script == r->pc &&
               r->g->combat.players[r->p].active == 1);
        assert(r->g->combat.cancels[r->p].mask == (r->op == 12 ? 0 : 0x5678) &&
               r->g->combat.cancels[r->p].pressed == (r->op == 12 ? 0 : 0x1234));
        assert(r->g->combat.guards[r->p].active == 1 && r->g->combat.commands[r->p].pending == 23 &&
               r->g->combat.commands[r->p].attack == 37);
    }
    if (address == r->target && r->n > 2 && !(address >= r->ptr && address - r->ptr < 4)) {
        ++r->target_seen;
        assert(r->g->combat.players[r->p].script == r->pc &&
               r->g->combat.guards[r->p].active == 1 && r->g->combat.commands[r->p].pending == 23);
    }
    if (address == r->missing) {
        *out = 0xee;
        return false;
    }
    if (r->override && address >= r->ptr && address - r->ptr < 4) {
        *out = (uint8_t)(r->override_word >> (8 * (address - r->ptr)));
        return true;
    }
    return vm_read_byte(NULL, address, out);
}

static void init(KiGame *g, unsigned p, unsigned c, uint32_t pc) {
    assert(ki_game_reset_players(g, p ? KI_CHARACTER_COMBO : c, p ? c : KI_CHARACTER_FULGORE, 0));
    g->simulation.fighters[p].script_rate = 320;
    g->combat.players[p] =
        (KiCombatState){.script = pc, .timer_q8 = 100, .frame = 9, .active = 1, .flags = 4};
    g->combat.cancels[p] = (KiCancelState){.mask = 0x5678, .pressed = 0x1234, .script = 0x88047508};
    g->combat.guards[p].active = 1;
    g->combat.guards[p].block_script = 0x88047508;
    g->combat.commands[p].pending = 23;
    g->combat.commands[p].attack = 37;
    g->combat.commands[p].defense = 19;
}

static Reader reader(KiGame *g, unsigned p, unsigned op, uint32_t pc, uint32_t target) {
    return (Reader){.g = g,
                    .p = p,
                    .op = op,
                    .pc = pc,
                    .ptr = ((pc + 8) & ~3u) - 4,
                    .target = target,
                    .missing = UINT32_MAX};
}

static KiCombatVmResult run(KiGame *g, Reader *r) {
    KiCombatVmReadContext c = {read_script, r};
    KiCombatVmResult d;
    KiInput i = {.down = true};
    advance_fighter_script_run(&g->combat, NULL, &g->simulation, r->p, &i, true, &c, &d);
    return d;
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void restore(const KiGame *g, KiGame *loaded) {
    uint8_t w[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(g, w, sizeof w);
    assert(n && ki_game_load(loaded, w, n));
    same(g, loaded);
}

static void latch(KiGame *g, Reader *r) {
    KiGame stopped = *g, loaded;
    restore(g, &loaded);
    unsigned n = r->n;
    KiCombatVmResult d = run(g, r);
    assert(d.status == KI_COMBAT_VM_LATCHED && r->n == n);
    same(g, &stopped);
    Reader rr = *r;
    rr.g = &loaded;
    d = run(&loaded, &rr);
    assert(d.status == KI_COMBAT_VM_LATCHED && rr.n == n);
    same(&loaded, &stopped);
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned full, p, c, op, pc, ptr, target, stored, cancel, local, frame, timer, n = 0;
    while (fscanf(f, "%x %x %x %x %x %x %x %x %x %x %x %x", &full, &p, &c, &op, &pc, &ptr, &target,
                  &stored, &cancel, &local, &frame, &timer) == 12) {
        KiGame g, before, expected;
        init(&g, p, c, pc);
        before = g;
        Reader r = reader(&g, p, op, pc, target);
        assert(r.ptr == ptr);
        KiCombatVmReadContext ctx = {read_script, &r};
        if (!full) {
            uint32_t cursor = pc, missing = 0xdeadbeef;
            assert(vm_jump_target(&g.combat, p, op, &ctx, &cursor, &missing));
            assert(cursor == local && g.combat.players[p].script == stored &&
                   missing == 0xdeadbeef && r.n == 4);
            expected = before;
            if (op == 12) {
                expected.combat.cancels[p].mask = expected.combat.cancels[p].pressed = 0;
            }
            same(&g, &expected);
        } else {
            KiCombatVmResult d = run(&g, &r);
            assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                   d.local_cursor == local && d.stored_script == stored && r.n == 8 &&
                   r.target_seen == 1);
            expected = before;
            ++expected.combat.players[p].age;
            expected.combat.players[p].script = stored;
            expected.combat.players[p].frame = frame;
            expected.combat.players[p].timer_q8 = (int)timer;
            same(&g, &expected);
        }
        assert((g.combat.cancels[p].mask | (g.combat.cancels[p].pressed << 16)) == cancel);
        unsigned first = full ? 2 : 0;
        for (unsigned k = 0; k < 4; ++k) {
            assert(r.addresses[first + k] == ptr + k);
        }
        ++n;
    }
    assert(feof(f) && !fclose(f) && n == 12);
    puts("JUMP source_word_corpus both_slots both_alignments real_banks "
         "boundary_and_complete7_frame full_codec passed");
}

static void partial(unsigned p, unsigned op, uint32_t pc, unsigned c) {
    uint32_t ptr = ((pc + 8) & ~3u) - 4, target = script_word(p, ptr);
    for (unsigned k = 0; k < 4; ++k) {
        KiGame g, before, expected, loaded, fresh;
        init(&g, p, c, pc);
        before = g;
        Reader r = reader(&g, p, op, pc, target);
        r.missing = ptr + k;
        KiCombatVmResult d = run(&g, &r);
        assert(d.status == KI_COMBAT_VM_STOPPED && d.source_address == 0x88006a20 &&
               d.read_address == ptr + k && d.local_cursor == ((pc + 8) & ~3u) &&
               d.stored_script == pc && d.reads_qualified && r.n == k + 3);
        expected = before;
        ++expected.combat.players[p].age;
        expected.combat.players[p].error = 0x88006a20;
        if (op == 12) {
            expected.combat.cancels[p].mask = expected.combat.cancels[p].pressed = 0;
        }
        same(&g, &expected);
        latch(&g, &r);
        /* Restore pre-call owners and rebind availability: compare a fresh call. */
        restore(&before, &loaded);
        fresh = before;
        Reader a = reader(&loaded, p, op, pc, target), b = reader(&fresh, p, op, pc, target);
        if (op == 12) {
            a.missing = target;
            b.missing = target;
        }
        KiCombatVmResult x = run(&loaded, &a), y = run(&fresh, &b);
        assert(x.status == y.status && x.source_address == y.source_address &&
               x.read_address == y.read_address && x.local_cursor == y.local_cursor &&
               x.stored_script == y.stored_script && x.reads_qualified == y.reads_qualified &&
               a.n == b.n);
        same(&loaded, &fresh);
    }
    /* Guarded crouch targets must reach target read before old finish_action cleanup. */
    KiGame g, before, expected;
    init(&g, p, c, pc);
    before = g;
    Reader r = reader(&g, p, op, pc, target);
    r.missing = target;
    KiCombatVmResult d = run(&g, &r);
    assert(d.source_address == 0x880067a8 && d.read_address == target && d.local_cursor == target &&
           d.stored_script == pc && r.target_seen == 1 && r.n == 7);
    expected = before;
    ++expected.combat.players[p].age;
    expected.combat.players[p].error = 0x880067a8;
    if (op == 12) {
        expected.combat.cancels[p].mask = expected.combat.cancels[p].pressed = 0;
    }
    same(&g, &expected);
    latch(&g, &r);
}

static void domains(unsigned p) {
    const uint32_t words[] = {0, 0xffffffff, 0x80000000, 0x88047508};
    for (unsigned op = 7; op <= 12; op += 5) {
        for (unsigned w = 0; w < 4; ++w) {
            KiGame g;
            uint32_t pc = 0x88047520;
            init(&g, p, 0, pc);
            Reader r = reader(&g, p, op, pc, words[w]);
            r.override = true;
            r.override_word = words[w];
            KiCombatVmReadContext ctx = {read_script, &r};
            uint32_t cursor = pc, missing = 0xdeadbeef;
            assert(vm_jump_target(&g.combat, p, op, &ctx, &cursor, &missing) &&
                   cursor == words[w] && missing == 0xdeadbeef &&
                   g.combat.players[p].script == pc && r.n == 4);
        }
    }
    for (unsigned k = 0; k < 4; ++k) {
        KiGame g;
        init(&g, p, 0, 0x88047520);
        Reader r = reader(&g, p, 7, 0x88047520, 0x88047508);
        r.missing = r.ptr + k;
        KiCombatVmReadContext ctx = {read_script, &r};
        uint32_t value = 0xdeadbeef, missing = 0;
        assert(!vm_read_word(&ctx, r.ptr, &value, &missing) && value == 0xdeadbeef &&
               missing == r.ptr + k);
    }
    KiGame g;
    init(&g, p, 0, 0x88047520);
    Reader r = reader(&g, p, 7, 0x88047520, 0);
    r.override = true;
    r.override_word = 0;
    KiCombatVmResult d = run(&g, &r);
    assert(d.source_address == 0x880067a8 && d.read_address == 0 && d.local_cursor == 0 &&
           d.stored_script == r.pc);
    /* Existing generic3 semantics are retained as unqualified, never newly accepted. */
    init(&g, p, KI_CHARACTER_THUNDER, 0x880531f8);
    r = reader(&g, p, 7, 0x880531f8, 0x880531d2);
    d = run(&g, &r);
    assert(r.target_seen == 1 && !d.reads_qualified);
    puts("JUMP synthetic zero_high_targets atomic_word poison_false and following3_unqualified "
         "passed");
}

static void no_order(void *v, unsigned p, unsigned f) {
    (void)v;
    (void)p;
    (void)f;
}

static uint32_t no_random(void *v) {
    (void)v;
    assert(0);
    return 0;
}

static void outer(unsigned p) {
    KiGame g, loaded;
    init(&g, p, 0, 0x88047520);
    Reader r = reader(&g, p, 7, 0x88047520, 0x88047508);
    r.missing = r.ptr + 2;
    KiCombatVmResult d = run(&g, &r);
    assert(d.source_address == 0x88006a20);
    restore(&g, &loaded);
    KiCombatAiHintHooks ai = {.shared = &loaded.cpu_ai_state.hints,
                              .random = no_random,
                              .action = ki_cpu_ai_hint_action_to,
                              .opcode60 = ki_cpu_ai_hint_opcode60,
                              .read_byte = ki_cpu_ai_data_read_byte};
    KiCombatRawActorHooks raw = {.slots = 1u << p};
    KiCombatHooks h = {.order = no_order, .ai_hints = &ai, .raw_actors = &raw};
    KiInput i = {0};
    KiGame before = loaded;
    KiRawActorPhaseResult x =
        ki_combat_actor_phase_raw_state(&loaded.combat, &h, &loaded.simulation, p, &i, 0xbeef);
    assert(x.status == KI_RAW_ACTOR_UNSUPPORTED && x.source_address == 0x88006a20 && !x.vm_calls &&
           x.vm_error == 0x88006a20);
    same(&loaded, &before);
    loaded.combat.round_ticks = 33;
    loaded.combat.announcer.music_flags = 15;
    for (unsigned q = 0; q < 2; ++q) {
        loaded.simulation.fighters[q].forced_control = true;
        loaded.simulation.fighters[q].forced_direction =
            (!loaded.combat.finish_committed && q != loaded.combat.round_loser &&
             abs(loaded.simulation.fighters[1].x_q8 - loaded.simulation.fighters[0].x_q8) <=
                 192 * 256)
                ? -loaded.simulation.fighters[q].facing
                : 0;
        loaded.simulation.fighters[q].motion_controls = false;
        loaded.simulation.fighters[q].combat_lock = true;
        loaded.simulation.fighters[q].shadow_height_q8 =
            loaded.simulation.fighters[q].elevation_q8 = 5000;
        loaded.simulation.fighters[q].gravity = loaded.simulation.fighters[q].velocity_y_q8 = 0;
        if (q != p) {
            loaded.combat.players[q].active = 0;
            loaded.combat.players[q].timer_q8 = 65536;
        }
    }
    before = loaded;
    uint8_t input[14] = {0};
    assert(!ki_game_step_raw_actors(&loaded, NULL, loaded.simulation.tick, input, NULL, NULL, NULL,
                                    NULL, NULL, &ai, &raw));
    assert(
        raw.results[p].source_address == 0x88006a20 && !raw.results[p].vm_calls &&
        loaded.simulation.tick == before.simulation.tick &&
        !memcmp(&loaded.hud, &before.hud, sizeof loaded.hud) &&
        !memcmp(&loaded.combat.players[p], &before.combat.players[p], sizeof(KiCombatState)) &&
        !memcmp(&loaded.simulation.fighters[p], &before.simulation.fighters[p], sizeof(KiFighter)));
    puts("JUMP restored6A20 raw_phase_and_game_stop no_selected_physics_retry passed");
}

static void interleave(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame a, b, prea, preb, stopped_a, stopped_b, loaded_a, loaded_b, fresh_a, fresh_b;
        init(&a, slot, 0, 0x880475f2);
        init(&b, 1 - slot, 1, 0x8805f528);
        prea = a;
        preb = b;
        Reader ar = reader(&a, slot, 7, 0x880475f2, 0x880475d8),
               br = reader(&b, 1 - slot, 12, 0x8805f528, 0x8805f3d6);
        ar.missing = ar.ptr + 3;
        br.missing = br.ptr + 1;
        KiCombatVmResult ad = run(&a, &ar);
        assert(ad.source_address == 0x88006a20);
        same(&b, &preb);
        KiCombatVmResult bd = run(&b, &br);
        assert(bd.source_address == 0x88006a20);
        stopped_a = a;
        stopped_b = b;
        unsigned an = ar.n, bn = br.n;
        ad = run(&a, &ar);
        assert(ad.status == KI_COMBAT_VM_LATCHED && ar.n == an);
        same(&a, &stopped_a);
        same(&b, &stopped_b);
        bd = run(&b, &br);
        assert(bd.status == KI_COMBAT_VM_LATCHED && br.n == bn);
        same(&a, &stopped_a);
        same(&b, &stopped_b);
        restore(&prea, &loaded_a);
        restore(&preb, &loaded_b);
        fresh_a = prea;
        fresh_b = preb;
        Reader x = reader(&loaded_a, slot, 7, 0x880475f2, 0x880475d8),
               y = reader(&loaded_b, 1 - slot, 12, 0x8805f528, 0x8805f3d6);
        y.missing = y.target;
        Reader fx = reader(&fresh_a, slot, 7, 0x880475f2, 0x880475d8),
               fy = reader(&fresh_b, 1 - slot, 12, 0x8805f528, 0x8805f3d6);
        fy.missing = fy.target;
        ad = run(&loaded_a, &x);
        assert(ad.status == KI_COMBAT_VM_RETURNED);
        same(&loaded_b, &preb);
        run(&fresh_a, &fx);
        same(&loaded_a, &fresh_a);
        bd = run(&loaded_b, &y);
        assert(bd.source_address == 0x880067a8);
        run(&fresh_b, &fy);
        same(&loaded_b, &fresh_b);
        same(&loaded_a, &fresh_a);
    }
    puts("JUMP alternating instances slots7_12 partial_latch_restore_rebind exact_codec PASS");
    return;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    for (unsigned p = 0; p < 2; ++p) {
        partial(p, 7, 0x88047520, 0);
        partial(p, 7, 0x880475f2, 0);
        partial(p, 12, 0x8805f528, 1);
        partial(p, 12, 0x88047a16, 0);
        domains(p);
        outer(p);
    }
    interleave();
    puts("JUMP bounded7_12 source_target_component PASS; source3/fullidle/nativeCount open");
    return 0;
}
