/* Source58 supplied original contexts; existing canonical BB/95 only. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <inttypes.h>
#include <stdio.h>

typedef struct {
    KiGame *g;
    KiGame before;
    unsigned slot, offset, count, calls, fail;
    bool full, change, changed;
    uint8_t changed_value;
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

static void owner(KiGame *g, unsigned p, unsigned off, uint8_t v) {
    assert(off == 0x95 || off == 0xbb);
    if (off == 0x95) {
        g->combat.commands[p].render_flags = v;
    } else {
        g->combat.commands[p].charge_count = v;
    }
}

static bool read_byte(void *u, uint32_t a, uint8_t *v) {
    Reader *r = u;
    assert(r->calls < r->count && r->addresses[r->calls] == a);
    assert(!memcmp(r->g, &r->before, sizeof *r->g));
    unsigned n = r->calls++;
    *v = n == r->fail ? 0xee : r->bytes[n];
    if (n != r->fail && r->change && n == (r->full ? 3u : 1u)) {
        owner(r->g, r->slot, r->offset, r->changed_value);
        owner(&r->before, r->slot, r->offset, r->changed_value);
        r->changed = true;
    }
    return n != r->fail;
}

static void init(KiGame *g, unsigned p, uint32_t cursor, unsigned off, uint8_t value) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->combat.players[p] = (KiCombatState){.script = cursor,
                                           .timer_q8 = 100,
                                           .frame = 9,
                                           .group = 17,
                                           .flags = 0xffffffff,
                                           .active = 1};
    g->simulation.fighters[p].script_rate = 320;
    g->simulation.fighters[p].push_radius_override = 42;
    g->combat.commands[p].pending = 23;
    g->combat.commands[p].orbit_count = 127;
    g->combat.commands[p].glow_phase = 85;
    g->combat.commands[p].charge_count = 85;
    g->combat.commands[p].render_flags = 127;
    if (off == 0x95 || off == 0xbb) {
        owner(g, p, off, value);
    }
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

static uint32_t target_for(uint32_t cursor, uint8_t cmp, uint32_t target) {
    return (((cursor + 10u) & ~3u) - 4u == cursor + 3u) ? (target & 0xffffff00u) | cmp : target;
}

static Reader sequence(KiGame *g, unsigned p, uint32_t cursor, unsigned off, uint8_t cmp,
                       uint32_t target, bool take, bool full, bool support) {
    Reader r = {.g = g, .before = *g, .slot = p, .offset = off, .fail = UINT32_MAX, .full = full};
    if (full) {
        ++r.before.combat.players[p].age;
        add(&r, cursor, 0);
        add(&r, cursor + 1, 58);
    }
    add(&r, cursor + 2, (uint8_t)off);
    add(&r, cursor + 3, cmp);
    if (take && !support) {
        for (unsigned i = 0; i < 4; ++i) {
            add(&r, ((cursor + 10u) & ~3u) - 4u + i, (uint8_t)(target >> (8 * i)));
        }
    }
    if (full && !support) {
        uint32_t next = take ? target : (cursor + 10u) & ~3u;
        add(&r, next, 7);
        add(&r, next + 1, 1);
    }
    return r;
}

static KiCombatVmResult run(Reader *r) {
    KiCombatVmReadContext c = {read_byte, r};
    KiCombatVmResult d;
    KiInput in = {.up = true, .attacks = 63};
    advance_fighter_script_run(&r->g->combat, NULL, &r->g->simulation, r->slot, &in, true, &c, &d);
    return d;
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    uint32_t p, cursor, off, cmp, value, failure, target, local, pc, bad;
    unsigned n = 0;
    while (fscanf(f,
                  "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32 " %" SCNx32 " %" SCNx32,
                  &p, &cursor, &off, &cmp, &value, &failure, &target, &local, &pc, &bad) == 10) {
        KiGame g, expected;
        init(&g, p, cursor, off, (uint8_t)value);
        expected = g;
        bool take = value == cmp;
        Reader r = sequence(&g, p, cursor, off, (uint8_t)cmp, target, take, false, false);
        if (failure < 2) {
            r.fail = failure;
        } else if (failure == 3 && take) {
            r.fail = 2;
        }
        KiCombatVmReadContext c = {read_byte, &r};
        uint32_t result = cursor, source = 0, missing = 0xaabbccdd;
        bool ok = vm_byte_equality(&g.combat, p, &c, &result, &source, &missing);
        assert(ok == !pc && result == local && r.calls == (pc ? r.fail + 1 : take ? 6u : 2u));
        if (pc) {
            assert(source == pc && missing == bad);
        } else {
            assert(missing == 0xaabbccdd);
        }
        same(&g, &expected);
        ++n;
    }
    assert(feof(f) && !fclose(f) && n == 128);
    puts("BYTE58 128eligible original-word BB95 complete/operand/targetpartial goldens PASS");
}

static void phases(void) {
    unsigned n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned residue = 0; residue < 4; ++residue) {
            for (unsigned k = 0; k < 2; ++k) {
                for (unsigned equal = 0; equal < 2; ++equal) {
                    for (unsigned fail = 0; fail < 7; ++fail) {
                        unsigned off = k ? 0xbb : 0x95;
                        uint8_t value = 128, cmp = equal ? 128 : 255;
                        uint32_t cursor = 0x880a1000 + residue, aligned = (cursor + 10u) & ~3u,
                                 target = target_for(cursor, cmp, 0x880a2000);
                        KiGame g, pre, expected, restored, fresh, noise;
                        init(&g, p, cursor, off, value);
                        pre = g;
                        Reader r =
                            sequence(&g, p, cursor, off, cmp, target, equal != 0, true, false);
                        if (fail == 1 || fail == 2) {
                            r.fail = fail + 1;
                        } else if (fail >= 3 && equal) {
                            r.fail = fail + 1;
                        }
                        KiCombatVmResult d = run(&r);
                        expected = pre;
                        ++expected.combat.players[p].age;
                        if (r.fail != UINT32_MAX) {
                            uint32_t pc = fail == 1   ? 0x88007984
                                          : fail == 2 ? 0x88007988
                                                      : 0x880079a8;
                            expected.combat.players[p].error = pc;
                            assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                                   d.source_address == pc &&
                                   d.read_address == r.addresses[r.fail] &&
                                   d.local_cursor == (fail <= 2 ? cursor : aligned) &&
                                   d.stored_script == cursor && r.calls == r.fail + 1 &&
                                   vm_source_support_stop(pc));
                            same(&g, &expected);
                            KiGame stopped = g;
                            unsigned calls = r.calls;
                            d = run(&r);
                            assert(d.status == KI_COMBAT_VM_LATCHED && r.calls == calls);
                            same(&g, &stopped);
                        } else {
                            uint32_t next = equal ? target : aligned;
                            expected.combat.players[p].script = next + 2;
                            expected.combat.players[p].frame = 7;
                            expected.combat.players[p].timer_q8 = 48;
                            assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                                   d.local_cursor == next + 2 && d.stored_script == next + 2 &&
                                   r.calls == (equal ? 10u : 6u));
                            same(&g, &expected);
                        }
                        restore(&pre, &restored);
                        fresh = pre;
                        init(&noise, 1 - p, 0x880a3000, 0xbb, 255);
                        Reader nr = sequence(&noise, 1 - p, 0x880a3000, 0xbb, 0, 0x880a2000, false,
                                             true, false);
                        assert(run(&nr).status == KI_COMBAT_VM_RETURNED);
                        KiGame finished = g;
                        Reader rr = sequence(&restored, p, cursor, off, cmp, target, equal != 0,
                                             true, false),
                               fr = sequence(&fresh, p, cursor, off, cmp, target, equal != 0, true,
                                             false);
                        rr.fail = r.fail;
                        fr.fail = r.fail;
                        KiCombatVmResult rd = run(&rr), fd = run(&fr);
                        assert(rd.status == fd.status && rd.local_cursor == fd.local_cursor &&
                               rd.source_address == fd.source_address &&
                               rd.read_address == fd.read_address &&
                               rd.stored_script == fd.stored_script && rr.calls == fr.calls);
                        same(&restored, &fresh);
                        same(&restored, &finished);
                        same(&g, &finished);
                        restore(&g, &restored);
                        ++n;
                    }
                }
            }
        }
    }
    assert(n == 224);
    puts("BYTE58 224bothslot/allresidue/atomicpartial/frame/latch/codec/restored-interleaved "
         "contexts PASS");
}

static void support(void) {
    unsigned n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned off = 0; off < 256; ++off) {
            if (off == 0x95 || off == 0xbb) {
                continue;
            }
            uint32_t cursor = 0x880a1001;
            KiGame g, expected;
            init(&g, p, cursor, off, 255);
            expected = g;
            Reader r = sequence(&g, p, cursor, off, 255, 0, false, false, true);
            KiCombatVmReadContext c = {read_byte, &r};
            uint32_t result = cursor, pc = 0, bad = 0;
            assert(!vm_byte_equality(&g.combat, p, &c, &result, &pc, &bad) && pc == 0x88007994 &&
                   bad == 0x8808bc00 + p * 256 + off && result == cursor + 10 && r.calls == 2);
            same(&g, &expected);
            ++n;
        }
    }
    assert(n == 508);
    const unsigned offsets[] = {0, 0x2c, 0x34, 0x48, 0x55, 0x5f, 0xff};
    n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned residue = 0; residue < 4; ++residue) {
            for (unsigned k = 0; k < 7; ++k) {
                for (unsigned fail = 0; fail < 3; ++fail) {
                    unsigned off = offsets[k];
                    uint32_t cursor = 0x880a1000 + residue, pc = fail == 0   ? 0x88007994
                                                                 : fail == 1 ? 0x88007984
                                                                             : 0x88007988;
                    KiGame g, pre, expected, restored;
                    init(&g, p, cursor, off, 255);
                    pre = g;
                    Reader r = sequence(&g, p, cursor, off, 255, 0, false, true, true);
                    if (fail) {
                        r.fail = fail + 1;
                    }
                    KiCombatVmResult d = run(&r);
                    assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                           d.source_address == pc &&
                           d.read_address ==
                               (fail ? r.addresses[r.fail] : 0x8808bc00 + p * 256 + off) &&
                           d.local_cursor == (fail ? cursor : cursor + 10) &&
                           d.stored_script == cursor && r.calls == (fail ? r.fail + 1 : 4) &&
                           vm_source_support_stop(pc));
                    expected = pre;
                    ++expected.combat.players[p].age;
                    expected.combat.players[p].error = pc;
                    same(&g, &expected);
                    restore(&pre, &restored);
                    Reader rr = sequence(&restored, p, cursor, off, 255, 0, false, true, true);
                    rr.fail = r.fail;
                    KiCombatVmResult rd = run(&rr);
                    assert(rd.status == d.status && rd.local_cursor == d.local_cursor &&
                           rd.read_address == d.read_address);
                    same(&g, &restored);
                    restore(&g, &restored);
                    ++n;
                }
            }
        }
    }
    assert(n == 168);
    puts("BYTE58 508allunknownoffset stops+168fullVM unknown/earlieroperand/unaligned partial "
         "restores PASS;five-proven-field table notnewadmission");
}

static void late(void) {
    unsigned n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned residue = 0; residue < 4; ++residue) {
            for (unsigned k = 0; k < 2; ++k) {
                for (unsigned v = 0; v < 3; ++v) {
                    unsigned off = k ? 0xbb : 0x95;
                    uint8_t value = v == 0 ? 0 : v == 1 ? 128 : 255;
                    uint32_t cursor = 0x880a1000 + residue,
                             target = target_for(cursor, value, 0x880a2000);
                    KiGame g, pre, expected, restored;
                    init(&g, p, cursor, off, value ^ 255);
                    pre = g;
                    Reader r = sequence(&g, p, cursor, off, value, target, true, true, false);
                    r.change = true;
                    r.changed_value = value;
                    KiCombatVmResult d = run(&r);
                    assert(r.changed && d.status == KI_COMBAT_VM_RETURNED &&
                           d.local_cursor == target + 2 && r.calls == 10);
                    expected = pre;
                    ++expected.combat.players[p].age;
                    owner(&expected, p, off, value);
                    expected.combat.players[p].script = target + 2;
                    expected.combat.players[p].frame = 7;
                    expected.combat.players[p].timer_q8 = 48;
                    same(&g, &expected);
                    restore(&pre, &restored);
                    Reader rr =
                        sequence(&restored, p, cursor, off, value, target, true, true, false);
                    rr.change = true;
                    rr.changed_value = value;
                    assert(run(&rr).status == d.status);
                    same(&g, &restored);
                    ++n;
                }
            }
        }
    }
    assert(n == 48);
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned k = 0; k < 2; ++k) {
            unsigned off = k ? 0xbb : 0x95;
            KiGame g, expected;
            init(&g, p, 0x880a1000, off, 255);
            expected = g;
            Reader r = sequence(&g, p, 0x880a1000, off, 255, 0, true, true, false);
            r.fail = 8;
            KiCombatVmResult d = run(&r);
            assert(d.status == KI_COMBAT_VM_STOPPED && d.source_address == 0x880067a8 &&
                   d.read_address == 0 && d.local_cursor == 0 && d.stored_script == 0x880a1000 &&
                   r.calls == 9);
            ++expected.combat.players[p].age;
            expected.combat.players[p].error = 0x880067a8;
            same(&g, &expected);
        }
    }
    puts("BYTE58 48actual BB95 late read/contradictory E0+glow/restore cases+4zero-target partials "
         "PASS");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    phases();
    support();
    late();
    puts("BYTE58 BB95only PASS;legacy/49/50/83/API/schema/default/caller/Count unchanged oropen");
    return 0;
}
