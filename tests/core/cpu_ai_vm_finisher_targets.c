/* Source49/50 supplied contexts; actual Game lock borrow, no natural caller claim. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <inttypes.h>
#include <stdio.h>

typedef struct {
    KiGame *g;
    KiGame before;
    unsigned slot, count, calls, fail, hook_mode;
    bool full;
    uint32_t post_danger;
    uint32_t addresses[12];
    uint8_t bytes[12];
} Reader;

static void add(Reader *r, uint32_t a, uint8_t b) {
    assert(r->count < 12);
    for (unsigned i = 0; i < r->count; ++i) {
        if (r->addresses[i] == a) {
            assert(r->bytes[i] == b);
        }
    }
    r->addresses[r->count] = a;
    r->bytes[r->count++] = b;
}

static bool read_byte(void *u, uint32_t a, uint8_t *v) {
    Reader *r = u;
    assert(r->calls < r->count && r->addresses[r->calls] == a);
    KiGame expected = r->before;
    if (!r->full || r->calls >= 2) {
        expected.combat.vitals[r->slot].danger = r->post_danger;
    }
    assert(!memcmp(r->g, &expected, sizeof *r->g));
    unsigned n = r->calls++;
    *v = n == r->fail ? 0xee : r->bytes[n];
    return n != r->fail;
}

static void init(KiGame *g, unsigned p, uint32_t cursor, uint16_t lock, uint32_t danger,
                 uint32_t bar, uint32_t life) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->combat.players[p] = (KiCombatState){.script = cursor,
                                           .timer_q8 = 100,
                                           .frame = 9,
                                           .group = 17,
                                           .flags = 0xffffffff,
                                           .active = 1};
    g->combat.vitals[p].life_q8 = life;
    g->combat.vitals[p].second_bar = bar;
    g->combat.vitals[p].danger = danger;
    g->combat.announcer.ultra_mode = lock ? 0 : 2;
    g->simulation.fighters[p].script_rate = 320;
    g->simulation.fighters[p].push_radius_override = 42;
    g->combat.commands[p].pending = 23;
    g->combat.cancels[p] = (KiCancelState){.mask = 0x5678, .pressed = 0x1234, .script = 0xaabbccdd};
    g->combat.guards[p].block_group = 0x1234;
    g->combat.guards[p].block_script = 0xcafebabe;
    g->cpu_ai_state.reserved[8] = 0x5a;
    g->cpu_ai_state.reserved[9] = 0xa5;
    g->cpu_ai_state.reserved[10] = (uint8_t)lock;
    g->cpu_ai_state.reserved[11] = (uint8_t)(lock >> 8);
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

static Reader sequence(KiGame *g, unsigned p, unsigned op, uint32_t cursor, uint32_t target,
                       bool take, bool stop, bool full, uint32_t post, unsigned hook_mode) {
    Reader r = {.g = g,
                .before = *g,
                .slot = p,
                .fail = UINT32_MAX,
                .hook_mode = hook_mode,
                .full = full,
                .post_danger = post};
    if (full) {
        ++r.before.combat.players[p].age;
        add(&r, cursor, 0);
        add(&r, cursor + 1, (uint8_t)op);
    }
    if (take && !stop) {
        for (unsigned i = 0; i < 4; ++i) {
            add(&r, ((cursor + 8u) & ~3u) - 4u + i, (uint8_t)(target >> (8 * i)));
        }
    }
    if (full && !stop) {
        uint32_t next = take ? target : (cursor + 8u) & ~3u;
        add(&r, next, 7);
        add(&r, next + 1, 1);
    }
    return r;
}

static KiCombatHooks borrowed_hooks(Reader *r) {
    return (KiCombatHooks){.finishing_locks =
                               r->hook_mode ? NULL : &r->g->cpu_ai_state.reserved[8]};
}

static KiCombatVmResult run(Reader *r) {
    KiCombatVmReadContext c = {read_byte, r};
    KiCombatVmResult d;
    KiInput in = {.up = true, .attacks = 63};
    KiCombatHooks hooks = borrowed_hooks(r);
    advance_fighter_script_run(&r->g->combat, r->hook_mode == 1 ? NULL : &hooks, &r->g->simulation,
                               r->slot, &in, true, &c, &d);
    return d;
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    uint32_t op, p, cursor, flags, lock, danger, bar, life, target, failure, local, pc, bad,
        reached, out_danger;
    unsigned n = 0;
    while (fscanf(f,
                  "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32 " %" SCNx32,
                  &op, &p, &cursor, &flags, &lock, &danger, &bar, &life, &target, &failure, &local,
                  &pc, &bad, &reached, &out_danger) == 15) {
        assert(op == 49 || op == 50);
        KiGame g, expected;
        init(&g, p, cursor, (uint16_t)lock, danger, bar, life);
        g.combat.players[p].flags = flags;
        expected = g;
        expected.combat.vitals[p].danger = out_danger;
        Reader r = sequence(&g, p, op, cursor, target, reached != 0, false, false, out_danger,
                            failure == 2 ? 1 : 0);
        if (failure == 1) {
            r.fail = 0;
        }
        KiCombatHooks h = borrowed_hooks(&r);
        KiCombatVmReadContext c = {read_byte, &r};
        uint32_t result = cursor, source = 0, missing = 0xaabbccdd;
        bool ok = vm_finisher_target(&g.combat, failure == 2 ? NULL : &h, p, &c, &result, &source,
                                     &missing);
        assert(ok == !failure && result == local && r.calls == (failure == 1 ? 1 : reached * 4));
        if (failure) {
            assert(source == pc && missing == bad);
        } else {
            assert(missing == 0xaabbccdd);
        }
        same(&g, &expected);
        ++n;
    }
    assert(feof(f) && !fclose(f) && n == 384);
    puts("FINISH49 384original-word complete/targetfail/missinglockgoldens withcanonicalGame9F12 "
         "andE4 publications PASS");
}

static void phases(void) {
    unsigned n = 0;
    for (unsigned op = 49; op <= 50; ++op) {
        for (unsigned p = 0; p < 2; ++p) {
            for (unsigned residue = 0; residue < 4; ++residue) {
                for (unsigned scenario = 0; scenario < 4; ++scenario) {
                    for (unsigned fail = 0; fail < 5; ++fail) {
                        uint32_t cursor = 0x880a1000 + residue,
                                 target = 0x880a2000 | (residue == 3 ? op : 0),
                                 aligned = (cursor + 8u) & ~3u;
                        uint16_t lock = scenario >= 2 ? 0x100 : 0;
                        uint32_t danger = scenario == 3 ? UINT32_MAX : 0,
                                 bar = scenario == 0 ? 0 : UINT32_MAX,
                                 life = scenario == 0 || scenario == 2 ? 0
                                        : scenario == 1                ? UINT32_MAX
                                                                       : 1;
                        if (scenario == 1) {
                            bar = 255;
                        }
                        bool take = scenario == 0 || scenario == 2;
                        uint32_t post = scenario >= 2 ? 1 : 0;
                        KiGame g, pre, expected, restored, fresh, noise;
                        init(&g, p, cursor, lock, danger, bar, life);
                        pre = g;
                        Reader r = sequence(&g, p, op, cursor, target, take, false, true, post, 0);
                        if (take && fail < 4) {
                            r.fail = 2 + fail;
                        }
                        KiCombatVmResult d = run(&r);
                        expected = pre;
                        ++expected.combat.players[p].age;
                        expected.combat.vitals[p].danger = post;
                        if (r.fail != UINT32_MAX) {
                            expected.combat.players[p].error = 0x880077e8;
                            assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                                   d.source_address == 0x880077e8 &&
                                   d.read_address == r.addresses[r.fail] &&
                                   d.local_cursor == aligned && d.stored_script == cursor &&
                                   r.calls == r.fail + 1 &&
                                   vm_source_support_stop(d.source_address));
                            same(&g, &expected);
                            KiGame stopped = g;
                            unsigned calls = r.calls;
                            r.hook_mode = 1;
                            d = run(&r);
                            assert(d.status == KI_COMBAT_VM_LATCHED && r.calls == calls &&
                                   d.source_address == 0x880077e8);
                            same(&g, &stopped);
                        } else {
                            uint32_t next = take ? target : aligned;
                            expected.combat.players[p].script = next + 2;
                            expected.combat.players[p].frame = 7;
                            expected.combat.players[p].timer_q8 = 48;
                            assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                                   d.local_cursor == next + 2 && d.stored_script == next + 2 &&
                                   r.calls == (take ? 8 : 4));
                            same(&g, &expected);
                        }
                        restore(&pre, &restored);
                        fresh = pre;
                        init(&noise, 1 - p, 0x880a3000, 0, 0, 255, UINT32_MAX);
                        Reader nr = sequence(&noise, 1 - p, 49, 0x880a3000, target, false, false,
                                             true, 0, 0);
                        assert(run(&nr).status == KI_COMBAT_VM_RETURNED);
                        KiGame finished = g;
                        Reader rr = sequence(&restored, p, op, cursor, target, take, false, true,
                                             post, 0),
                               fr = sequence(&fresh, p, op, cursor, target, take, false, true, post,
                                             0);
                        KiCombatVmResult rd = run(&rr), fd = run(&fr);
                        assert(rd.status == fd.status && rd.reads_qualified && fd.reads_qualified &&
                               rd.local_cursor == fd.local_cursor &&
                               rd.stored_script == fd.stored_script && rr.calls == fr.calls);
                        same(&restored, &fresh);
                        same(&g, &finished);
                        restore(&g, &restored);
                        ++n;
                    }
                }
            }
        }
    }
    assert(n == 320);
    puts("FINISH49 "
         "320bothslot/allresidue/canonicalhighbytelock/overwrittenwideE4/skippedowners/atomicbytes/"
         "frame/latch/restore/interleave PASS");
}

static void support(void) {
    unsigned n = 0;
    for (unsigned op = 49; op <= 50; ++op) {
        for (unsigned p = 0; p < 2; ++p) {
            for (unsigned residue = 0; residue < 4; ++residue) {
                for (unsigned which = 0; which < 8; ++which) {
                    uint32_t cursor = 0x880a1000 + residue, aligned = (cursor + 8u) & ~3u,
                             target = 0x880a2000 | (residue == 3 ? op : 0);
                    uint16_t lock = which == 4 || which == 5 ? 0x100 : 0;
                    uint32_t danger = which == 0                 ? 256
                                      : which == 1 || which == 4 ? UINT32_MAX
                                      : which == 6 || which == 7 ? 255
                                                                 : 0;
                    uint32_t bar = which == 2 ? 256 : which == 3 || which >= 4 ? UINT32_MAX : 0;
                    uint32_t life = which == 0 || which == 2 || which == 5 ? UINT32_MAX
                                    : which == 4 || which == 6             ? 0x10000
                                    : which == 7                           ? 65535
                                                                           : 0;
                    bool stop = which != 7;
                    uint32_t post = lock ? 1 : danger,
                             pc = which < 2   ? 0x880077c0
                                  : which < 4 ? 0x880077cc
                                              : 0x880077d8,
                             field = 0x8808bc00 + p * 256 +
                                     (which < 2   ? 0xe4
                                      : which < 4 ? 0x8f
                                                  : 0x54);
                    KiGame g, pre, expected, restored;
                    init(&g, p, cursor, lock, danger, bar, life);
                    pre = g;
                    Reader r = sequence(&g, p, op, cursor, target, false, stop, true, post, 0);
                    KiCombatVmResult d = run(&r);
                    expected = pre;
                    ++expected.combat.players[p].age;
                    expected.combat.vitals[p].danger = post;
                    if (stop) {
                        expected.combat.players[p].error = pc;
                        assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                               d.source_address == pc && d.read_address == field &&
                               d.local_cursor == aligned && d.stored_script == cursor &&
                               r.calls == 2 && vm_source_support_stop(pc));
                        same(&g, &expected);
                    } else {
                        expected.combat.players[p].script = aligned + 2;
                        expected.combat.players[p].frame = 7;
                        expected.combat.players[p].timer_q8 = 48;
                        assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                               r.calls == 4);
                        same(&g, &expected);
                    }
                    restore(&pre, &restored);
                    Reader rr =
                        sequence(&restored, p, op, cursor, target, false, stop, true, post, 0);
                    KiCombatVmResult rd = run(&rr);
                    assert(rd.status == d.status && rd.local_cursor == d.local_cursor &&
                           rd.source_address == d.source_address &&
                           rd.read_address == d.read_address);
                    same(&g, &restored);
                    restore(&g, &restored);
                    ++n;
                }
            }
        }
    }
    assert(n == 128);
    for (unsigned op = 49; op <= 50; ++op) {
        for (unsigned p = 0; p < 2; ++p) {
            for (unsigned residue = 0; residue < 4; ++residue) {
                for (unsigned mode = 1; mode <= 2; ++mode) {
                    for (unsigned old = 0; old < 2; ++old) {
                        uint32_t cursor = 0x880a1000 + residue;
                        KiGame g, pre, restored;
                        init(&g, p, cursor, 0x100, old ? UINT32_MAX : 0, UINT32_MAX, UINT32_MAX);
                        pre = g;
                        Reader r = sequence(&g, p, op, cursor, 0, false, true, true,
                                            pre.combat.vitals[p].danger, mode);
                        KiCombatVmResult d = run(&r);
                        assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                               d.source_address == 0x880077a4 && d.read_address == 0x88089f12 &&
                               d.local_cursor == cursor && d.stored_script == cursor &&
                               r.calls == 2 && vm_source_support_stop(d.source_address));
                        ++pre.combat.players[p].age;
                        pre.combat.players[p].error = 0x880077a4;
                        same(&g, &pre);
                        restore(&g, &restored);
                    }
                }
            }
        }
    }
    for (unsigned op = 49; op <= 50; ++op) {
        for (unsigned p = 0; p < 2; ++p) {
            KiGame g, expected;
            init(&g, p, 0x880a1000, 0xffff, 255, UINT32_MAX, 0);
            expected = g;
            Reader r = sequence(&g, p, op, 0x880a1000, 0, true, false, true, 1, 0);
            r.fail = 6;
            KiCombatVmResult d = run(&r);
            assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                   d.source_address == 0x880067a8 && d.read_address == 0 && d.local_cursor == 0 &&
                   d.stored_script == 0x880a1000 && r.calls == 7);
            ++expected.combat.players[p].age;
            expected.combat.players[p].error = 0x880067a8;
            expected.combat.vitals[p].danger = 1;
            same(&g, &expected);
        }
    }
    puts("FINISH49 128reachedwidth/skippedwidebar+64NULLhooks/locks+4FFFFlock/zero-target "
         "partialE4 cases PASS;native supportstops nothardwaretraps");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    phases();
    support();
    puts("FINISH49/50only PASS;83/default/legacy/API/schema/caller/Count unchanged oropen");
    return 0;
}
