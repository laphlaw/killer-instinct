/* Source42 raw34 is an explicit conditioned external byte, never Game group. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <inttypes.h>
#include <stdio.h>

typedef struct {
    KiGame *g;
    KiGame before;
    unsigned p, count, calls, fail, mode, groups;
    bool full, change;
    uint8_t group, flags_after;
    uint32_t target;
    uint32_t addresses[10];
    uint8_t bytes[10];
} Reader;

static void add(Reader *r, uint32_t a, uint8_t b) {
    assert(r->count < 10);
    for (unsigned i = 0; i < r->count; ++i) {
        if (r->addresses[i] == a) {
            assert(r->bytes[i] == b);
        }
    }
    r->addresses[r->count] = a;
    r->bytes[r->count++] = b;
}

static void init(KiGame *g, unsigned p, uint32_t cursor, uint32_t flags) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->combat.players[p] = (KiCombatState){.script = cursor,
                                           .timer_q8 = 100,
                                           .frame = 9,
                                           .group = 0xabcd0001,
                                           .flags = flags,
                                           .active = 1};
    g->simulation.fighters[p].script_rate = 320;
    g->simulation.fighters[p].motion_group = 127;
    g->combat.base_group[p] = 128;
    g->combat.guards[p].block_group = 0x77;
    g->combat.guards[p].block_script = 0x12345678;
    g->combat.cancels[p] = (KiCancelState){.mask = 0x5678, .pressed = 0x1234, .script = 0xaabbccdd};
    g->combat.commands[p].pending = 23;
    g->palette_commands = (KiPaletteCommandState){0xdeadbeef, 128, 255};
    g->effect_config = (KiEffectConfig){255, 128};
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void restore(const KiGame *a, KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_load(b, x, n));
    same(a, b);
}

static void post_guards(Reader *r, KiGame *e) {
    uint8_t flags = (uint8_t)e->combat.players[r->p].flags;
    bool transfer = (flags & 0xc0) == 0x40;
    e->combat.guards[r->p].block_group = transfer ? 0 : r->group;
    e->combat.guards[r->p].block_script = transfer ? 0 : r->target;
}

static bool program(void *u, uint32_t a, uint8_t *v) {
    Reader *r = u;
    assert(r->calls < r->count && r->addresses[r->calls] == a);
    KiGame e = r->before;
    if (r->full && r->calls >= 6) {
        post_guards(r, &e);
    }
    assert(!memcmp(r->g, &e, sizeof e));
    unsigned n = r->calls++;
    *v = n == r->fail ? 0xee : r->bytes[n];
    if (r->change && n == 5 && n != r->fail) {
        r->g->combat.players[r->p].flags = r->flags_after;
        r->before.combat.players[r->p].flags = r->flags_after;
    }
    return n != r->fail;
}

static bool group_read(void *u, unsigned p, uint8_t *v) {
    Reader *r = u;
    assert(p == r->p && r->calls == (r->full ? 2u : 0u) && !r->groups);
    assert(!memcmp(r->g, &r->before, sizeof *r->g));
    ++r->groups;
    *v = r->mode == 3 ? 0xee : r->group;
    return r->mode != 3;
}

static KiCombatHooks hooks(Reader *r) {
    return (KiCombatHooks){.read_vm_group34 = r->mode == 2 ? NULL : group_read,
                           .vm_group34_context = r};
}

static uint32_t target_for(uint32_t cursor, uint32_t target) {
    return (((cursor + 8u) & ~3u) - 4u == cursor + 1u) ? (target & 0xffffff00u) | 42u : target;
}

static Reader sequence(KiGame *g, unsigned p, uint32_t cursor, uint8_t rawgroup, uint32_t target,
                       bool full, bool stop) {
    Reader r = {.g = g,
                .before = *g,
                .p = p,
                .fail = UINT32_MAX,
                .group = rawgroup,
                .full = full,
                .target = target};
    if (full) {
        ++r.before.combat.players[p].age;
        add(&r, cursor, 0);
        add(&r, cursor + 1, 42);
    }
    for (unsigned i = 0; i < 4; ++i) {
        add(&r, ((cursor + 8u) & ~3u) - 4u + i, (uint8_t)(target >> (8 * i)));
    }
    if (full && !stop) {
        bool take = (g->combat.players[p].flags & 0xc0) == 0x40;
        uint32_t next = take ? target : (cursor + 8u) & ~3u;
        add(&r, next, 7);
        add(&r, next + 1, 1);
    }
    return r;
}

static KiCombatVmResult run(Reader *r) {
    KiCombatVmReadContext c = {program, r};
    KiCombatVmResult d;
    KiInput in = {.up = true, .attacks = 63};
    KiCombatHooks h = hooks(r);
    advance_fighter_script_run(&r->g->combat, r->mode == 1 ? NULL : &h, &r->g->simulation, r->p,
                               &in, true, &c, &d);
    return d;
}

static void equal_result(KiCombatVmResult a, KiCombatVmResult b) {
    assert(a.status == b.status && a.source_address == b.source_address &&
           a.read_address == b.read_address && a.local_cursor == b.local_cursor &&
           a.stored_script == b.stored_script && a.reads_qualified == b.reads_qualified);
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    uint32_t p, cursor, group, flags, target, failure, local, pc, bad, out16, outB0;
    unsigned n = 0;
    while (fscanf(f,
                  "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32,
                  &p, &cursor, &group, &flags, &target, &failure, &local, &pc, &bad, &out16,
                  &outB0) == 11) {
        KiGame g, expected;
        init(&g, p, cursor, flags);
        expected = g;
        Reader r = sequence(&g, p, cursor, (uint8_t)group, target, false, false);
        r.mode = failure == 0 ? 3 : 0;
        if (failure == 1) {
            r.fail = 0;
        }
        KiCombatHooks h = hooks(&r);
        KiCombatVmReadContext c = {program, &r};
        uint32_t result = cursor, source = 0, missing = 0xaabbccdd;
        bool ok = vm_guard_register(&g.combat, &h, p, &c, &result, &source, &missing);
        assert(ok == !pc && result == local &&
               r.calls == (failure == 0   ? 0
                           : failure == 1 ? 1
                                          : 4) &&
               r.groups == 1);
        if (pc) {
            assert(source == pc && missing == bad);
        } else {
            assert(missing == 0xaabbccdd);
        }
        expected.combat.guards[p].block_group = out16;
        expected.combat.guards[p].block_script = outB0;
        same(&g, &expected);
        ++n;
    }
    assert(feof(f) && !fclose(f) && n == 480);
    puts("GUARD42 480original complete/borrowmissing/targetfailure goldens "
         "independentraw34/canonical16B0 PASS");
}

static void phases(void) {
    unsigned n = 0;
    const unsigned flags[] = {0, 0x40, 0x80, 0xc0};
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned residue = 0; residue < 4; ++residue) {
            for (unsigned k = 0; k < 4; ++k) {
                for (unsigned raw = 0; raw < 2; ++raw) {
                    for (unsigned fail = 0; fail < 5; ++fail) {
                        uint32_t cursor = 0x880a1000 + residue, aligned = (cursor + 8u) & ~3u,
                                 target = target_for(cursor, 0x880a2000);
                        uint8_t group = raw ? 255 : 0;
                        KiGame g, pre, expected, restored, noise;
                        init(&g, p, cursor, 0xabcd0000u | flags[k]);
                        g.combat.guards[p].block_group = UINT32_MAX;
                        pre = g;
                        Reader r = sequence(&g, p, cursor, group, target, true, false);
                        if (fail < 4) {
                            r.fail = 2 + fail;
                        }
                        KiCombatVmResult d = run(&r);
                        expected = pre;
                        ++expected.combat.players[p].age;
                        if (fail < 4) {
                            expected.combat.players[p].error = 0x880075e0;
                            assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                                   d.source_address == 0x880075e0 &&
                                   d.read_address == r.addresses[r.fail] &&
                                   d.local_cursor == aligned && d.stored_script == cursor &&
                                   r.calls == r.fail + 1 && r.groups == 1 &&
                                   vm_source_support_stop(d.source_address));
                            same(&g, &expected);
                            KiGame stopped = g;
                            unsigned reads = r.calls, groups = r.groups;
                            d = run(&r);
                            assert(d.status == KI_COMBAT_VM_LATCHED && r.calls == reads &&
                                   r.groups == groups);
                            same(&g, &stopped);
                        } else {
                            bool take = flags[k] == 0x40;
                            uint32_t next = take ? target : aligned;
                            expected.combat.players[p].script = next + 2;
                            expected.combat.players[p].frame = 7;
                            expected.combat.players[p].timer_q8 = 48;
                            post_guards(&r, &expected);
                            assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                                   d.local_cursor == next + 2 && d.stored_script == next + 2 &&
                                   r.calls == 8 && r.groups == 1);
                            same(&g, &expected);
                        }
                        restore(&pre, &restored);
                        init(&noise, 1 - p, 0x880a3000, 0);
                        Reader nr =
                            sequence(&noise, 1 - p, 0x880a3000, 128, 0x880a4000, true, false);
                        assert(run(&nr).status == KI_COMBAT_VM_RETURNED);
                        KiGame finished = g;
                        Reader rr = sequence(&restored, p, cursor, group, target, true, false);
                        rr.fail = r.fail;
                        KiCombatVmResult rd = run(&rr);
                        if (fail < 4) {
                            assert(rd.status == KI_COMBAT_VM_STOPPED &&
                                   rd.source_address == 0x880075e0);
                        } else {
                            equal_result(d, rd);
                        }
                        same(&g, &finished);
                        same(&restored, &finished);
                        restore(&g, &restored);
                        ++n;
                    }
                }
            }
        }
    }
    assert(n == 320);
    puts("GUARD42 "
         "320bothslot/allresidue/mandatoryatomicLW/flags/highbits/wideold16/frame/latch/codec/"
         "interleave PASS");
}

static void missing(void) {
    unsigned n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned residue = 0; residue < 4; ++residue) {
            for (unsigned mode = 1; mode <= 3; ++mode) {
                uint32_t cursor = 0x880a1000 + residue;
                KiGame g, pre, expected, restored;
                init(&g, p, cursor, 0xffffffff);
                pre = g;
                Reader r = sequence(&g, p, cursor, 255, target_for(cursor, 0x880a2000), true, true);
                r.mode = mode;
                KiCombatVmResult d = run(&r);
                assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                       d.source_address == 0x880075d4 && d.read_address == 0x8808bc34 + p * 256 &&
                       d.local_cursor == cursor + 8 && d.stored_script == cursor && r.calls == 2 &&
                       r.groups == (mode == 3) && vm_source_support_stop(d.source_address));
                expected = pre;
                ++expected.combat.players[p].age;
                expected.combat.players[p].error = 0x880075d4;
                same(&g, &expected);
                restore(&pre, &restored);
                Reader rr =
                    sequence(&restored, p, cursor, 255, target_for(cursor, 0x880a2000), true, true);
                rr.mode = mode;
                equal_result(d, run(&rr));
                same(&g, &restored);
                ++n;
            }
        }
    }
    assert(n == 24);
    puts("GUARD42 24NULLhooks/NULLreader/falsepoison unalignedstop/restore cases PASS");
}

static void synthetic(void) {
    unsigned n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned residue = 0; residue < 4; ++residue) {
            for (unsigned raw = 0; raw < 3; ++raw) {
                uint8_t group = raw == 0 ? 0 : raw == 1 ? 128 : 255;
                uint32_t cursor = 0x880a1000 + residue, target = target_for(cursor, 0x880a2000);
                KiGame g, expected;
                init(&g, p, cursor, 0);
                expected = g;
                Reader r = sequence(&g, p, cursor, group, target, true, true);
                r.change = true;
                r.flags_after = 0x40;
                add(&r, target, 7);
                add(&r, target + 1, 1);
                KiCombatVmResult d = run(&r);
                assert(d.status == KI_COMBAT_VM_RETURNED && d.local_cursor == target + 2 &&
                       r.calls == 8 && r.groups == 1);
                ++expected.combat.players[p].age;
                expected.combat.players[p].flags = 0x40;
                expected.combat.players[p].script = target + 2;
                expected.combat.players[p].frame = 7;
                expected.combat.players[p].timer_q8 = 48;
                expected.combat.guards[p].block_group = expected.combat.guards[p].block_script = 0;
                same(&g, &expected);
                ++n;
            }
        }
    }
    assert(n == 24);
    puts("GUARD42 24synthetic lateflags observation tests(readers normallyreadonly), no "
         "earlycachedflags PASS");
    for (unsigned p = 0; p < 2; ++p) {
        KiGame g, expected;
        init(&g, p, 0x880a1000, 0x40);
        expected = g;
        Reader r = sequence(&g, p, 0x880a1000, 255, 0, true, false);
        r.fail = 6;
        KiCombatVmResult d = run(&r);
        assert(d.status == KI_COMBAT_VM_STOPPED && d.source_address == 0x880067a8 &&
               d.read_address == 0 && d.local_cursor == 0 && r.calls == 7);
        ++expected.combat.players[p].age;
        expected.combat.players[p].error = 0x880067a8;
        expected.combat.guards[p].block_group = expected.combat.guards[p].block_script = 0;
        same(&g, &expected);
    }
    puts("GUARD42 twozero-target transfer-clears beforefetch failure PASS");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    phases();
    missing();
    synthetic();
    puts("GUARD42 conditionedborrowonly PASS;Gameforwarding in "
         "unchangedlandingassertions;natural/default/Count/fullAI open");
    return 0;
}
