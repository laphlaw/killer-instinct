/* Supplied source24/59/83/76 contexts; no natural call/wholeVM acceptance. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <inttypes.h>
#include <stdio.h>

typedef struct {
    KiGame *g;
    KiGame before;
    unsigned slot, count, calls, fail;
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
    assert(!memcmp(r->g, &r->before, sizeof *r->g));
    unsigned n = r->calls++;
    *v = n == r->fail ? 0xee : r->bytes[n];
    return n != r->fail;
}

static void init(KiGame *g, unsigned p, uint32_t cursor, uint32_t flags, uint32_t life,
                 uint32_t bar) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->combat.players[p] = (KiCombatState){
        .script = cursor, .timer_q8 = 100, .frame = 9, .group = 17, .flags = flags, .active = 1};
    g->combat.vitals[p].life_q8 = life;
    g->combat.vitals[p].second_bar = bar;
    g->combat.vitals[p].danger = UINT32_MAX;
    g->combat.announcer.ultra_mode = 2;
    g->simulation.fighters[p].script_rate = 320;
    g->combat.commands[p].pending = 23;
    g->combat.cancels[p] = (KiCancelState){.mask = 0x5678, .pressed = 0x1234, .script = 0xaabbccdd};
    g->combat.guards[p].block_group = 0x1234;
    g->combat.guards[p].block_script = 0xcafebabe;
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
                       bool taken, bool width_stop, bool full) {
    Reader r = {.g = g, .before = *g, .slot = p, .fail = UINT32_MAX};
    if (full) {
        ++r.before.combat.players[p].age;
        add(&r, cursor, 0);
        add(&r, cursor + 1, (uint8_t)op);
    }
    if (taken && !width_stop) {
        for (unsigned i = 0; i < 4; ++i) {
            add(&r, ((cursor + 8u) & ~3u) - 4u + i, (uint8_t)(target >> (8 * i)));
        }
    }
    if (full && !width_stop) {
        uint32_t next = taken ? target : (cursor + 8u) & ~3u;
        add(&r, next, 7);
        add(&r, next + 1, 1);
    }
    return r;
}

static bool forbidden(void *u, uint8_t *v) {
    (void)u;
    (void)v;
    assert(0 && "unreached owner provider");
    return false;
}

static KiCombatVmResult run(Reader *r) {
    KiCombatVmReadContext c = {read_byte, r};
    KiCombatVmResult d;
    KiInput in = {.up = true, .attacks = 63};
    KiCombatHooks hooks = {.read_625c = forbidden, .read_logical49 = forbidden};
    advance_fighter_script_run(&r->g->combat, &hooks, &r->g->simulation, r->slot, &in, true, &c,
                               &d);
    return d;
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    uint32_t op, p, cursor, flags, lock, danger, bar, life, target, failure, local, pc, bad,
        reached;
    unsigned n = 0;
    while (fscanf(f,
                  "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32,
                  &op, &p, &cursor, &flags, &lock, &danger, &bar, &life, &target, &failure, &local,
                  &pc, &bad, &reached) == 14) {
        KiGame g, pre;
        init(&g, p, cursor, flags, life, bar);
        g.combat.vitals[p].danger = danger;
        g.cpu_ai_state.reserved[10] = (uint8_t)lock;
        g.cpu_ai_state.reserved[11] = (uint8_t)(lock >> 8);
        pre = g;
        Reader r = sequence(&g, p, op, cursor, target, reached != 0, false, false);
        if (failure) {
            r.fail = 0;
        }
        KiCombatVmReadContext c = {read_byte, &r};
        uint32_t out = cursor, source = 0, missing = 0xaabbccdd;
        bool ok = vm_conditional_target(&g.combat, p, op, &c, &out, &source, &missing);
        assert(ok == !failure && out == local && r.calls == (failure ? 1 : reached * 4));
        if (failure) {
            assert(source == pc && missing == bad);
        } else {
            assert(missing == 0xaabbccdd);
        }
        same(&g, &pre);
        ++n;
    }
    assert(feof(f) && !fclose(f) && n == 552);
    puts("COND4 552source-derived complete/failedtargetgoldens exactlocal/owners/readorder/codec "
         "PASS");
}

static void phases(void) {
    unsigned n = 0;
    const unsigned ops[] = {24, 59, 83, 76};
    for (unsigned k = 0; k < 4; ++k) {
        for (unsigned p = 0; p < 2; ++p) {
            for (unsigned residue = 0; residue < 4; ++residue) {
                for (unsigned take = 0; take < 2; ++take) {
                    for (unsigned fail = 0; fail < 5; ++fail) {
                        unsigned op = ops[k];
                        uint32_t cursor = 0x880a1000 + residue,
                                 target = 0x880a2000 | (residue == 3 ? op : 0),
                                 aligned = (cursor + 8u) & ~3u;
                        uint32_t flags = op == 24   ? (take ? 0xffffff80 : 0xffffff00)
                                         : op == 59 ? (take ? 0xffffff40 : 0xffffff00)
                                                    : UINT32_MAX;
                        uint32_t life = op == 83   ? (take ? 0 : 1)
                                        : op == 76 ? (take ? 1 : 0)
                                                   : UINT32_MAX,
                                 bar = op == 76 ? (take ? UINT32_MAX : 255) : UINT32_MAX;
                        KiGame g, pre, expected, restored, fresh, noise;
                        init(&g, p, cursor, flags, life, bar);
                        pre = g;
                        Reader r = sequence(&g, p, op, cursor, target, take != 0, false, true);
                        if (take && fail < 4) {
                            r.fail = 2 + fail;
                        }
                        KiCombatVmResult d = run(&r);
                        expected = pre;
                        ++expected.combat.players[p].age;
                        if (r.fail != UINT32_MAX) {
                            uint32_t pc = op == 24 || op == 59 ? 0x8800721c
                                          : op == 83           ? 0x880077e8
                                                               : 0x88007f80;
                            expected.combat.players[p].error = pc;
                            assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                                   d.source_address == pc &&
                                   d.read_address == r.addresses[r.fail] &&
                                   d.local_cursor == aligned && d.stored_script == cursor &&
                                   r.calls == r.fail + 1 && vm_source_support_stop(pc));
                            same(&g, &expected);
                            KiGame stopped = g;
                            unsigned calls = r.calls;
                            d = run(&r);
                            assert(d.status == KI_COMBAT_VM_LATCHED && r.calls == calls);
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
                        init(&noise, 1 - p, 0x880a3000, 0, 1, 0);
                        Reader nr =
                            sequence(&noise, 1 - p, 83, 0x880a3000, target, false, false, true);
                        assert(run(&nr).status == KI_COMBAT_VM_RETURNED);
                        KiGame finished = g;
                        Reader rr = sequence(&restored, p, op, cursor, target, take != 0, false,
                                             true),
                               fr = sequence(&fresh, p, op, cursor, target, take != 0, false, true);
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
    puts("COND4 320bothslots/allresidues/atomicbytefailures/latch/frame/codec/restoredinterleaved "
         "contexts PASS");
}

static void support(void) {
    unsigned n = 0;
    const uint32_t wide[] = {0x10000, UINT32_MAX};
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned residue = 0; residue < 4; ++residue) {
            for (unsigned k = 0; k < 2; ++k) {
                for (unsigned which = 0; which < 4; ++which) {
                    unsigned op = which == 0 ? 83 : 76;
                    uint32_t cursor = 0x880a1000 + residue, aligned = (cursor + 8u) & ~3u;
                    uint32_t life = which < 2    ? wide[k]
                                    : which == 2 ? 0
                                                 : 65535,
                             bar = which < 2    ? 0
                                   : which == 2 ? (k ? UINT32_MAX : 256)
                                                : UINT32_MAX;
                    bool stopped = which != 3;
                    uint32_t target = 0x880a2000 | (residue == 3 ? op : 0);
                    KiGame g, pre, expected, restored;
                    init(&g, p, cursor, UINT32_MAX, life, bar);
                    pre = g;
                    Reader r = sequence(&g, p, op, cursor, target, !stopped, stopped, true);
                    KiCombatVmResult d = run(&r);
                    expected = pre;
                    ++expected.combat.players[p].age;
                    if (stopped) {
                        uint32_t pc = which == 0   ? 0x880077d8
                                      : which == 1 ? 0x88007f5c
                                                   : 0x88007f70;
                        uint32_t field = 0x8808bc00 + p * 256 + (which == 2 ? 0x8f : 0x54);
                        expected.combat.players[p].error = pc;
                        assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                               d.source_address == pc && d.read_address == field &&
                               d.local_cursor == (which == 1 ? cursor : aligned) &&
                               d.stored_script == cursor && r.calls == 2 &&
                               vm_source_support_stop(pc));
                        same(&g, &expected);
                    } else {
                        expected.combat.players[p].script = target + 2;
                        expected.combat.players[p].frame = 7;
                        expected.combat.players[p].timer_q8 = 48;
                        assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                               d.local_cursor == target + 2 && r.calls == 8);
                        same(&g, &expected);
                    }
                    restore(&pre, &restored);
                    Reader rr = sequence(&restored, p, op, cursor, target, !stopped, stopped, true);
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
    assert(n == 64);
    /* 83 never reads an unsupported bar, global9F12, dangerE4 or flags2C. */
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned life_case = 0; life_case < 3; ++life_case) {
            uint32_t life = life_case == 0 ? 0 : life_case == 1 ? 1 : 65535;
            KiGame g, pre;
            init(&g, p, 0x880a1000, UINT32_MAX, life, UINT32_MAX);
            pre = g;
            Reader r = sequence(&g, p, 83, 0x880a1000, 0x880a2000, life == 0, false, true);
            KiCombatVmResult d = run(&r);
            assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified);
            assert(g.combat.vitals[p].second_bar == pre.combat.vitals[p].second_bar &&
                   g.combat.vitals[p].danger == pre.combat.vitals[p].danger &&
                   g.combat.players[p].flags == pre.combat.players[p].flags);
        }
    }
    puts("COND4 64native-wide reached-width/phase diagnostics+FFFFlife "
         "skippedwidebar/restore;83poisonedunreadowners PASS(native representation stops,not "
         "hardwaretraps)");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    phases();
    support();
    puts("COND4 source24/59/83/76only PASS;otherhandlers/default/legacy/wholeVM/Count "
         "unchanged/open");
    return 0;
}
