/* Supplied original-word opcode10 contexts; no natural program admission. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <inttypes.h>
#include <stdio.h>

typedef struct {
    KiGame *game;
    unsigned slot, calls;
    uint32_t cursor, mask, target, missing, addresses[32];
} Reader;

static uint32_t aligned(const Reader *r) {
    return (r->cursor + 10u) & ~3u;
}

static bool read_script(void *context, uint32_t address, uint8_t *value) {
    Reader *r = context;
    assert(r->calls < 32);
    r->addresses[r->calls++] = address;
    uint32_t pointer = aligned(r) - 4u;
    KiCancelState *cancel = &r->game->combat.cancels[r->slot];
    assert(cancel->pressed == 0x1234);
    if (address >= pointer && address - pointer < 4) {
        assert(cancel->mask == r->mask && cancel->script == 0xaabbccddu);
    }
    if (address == r->missing) {
        *value = 0xee;
        return false;
    }
    if (address >= r->cursor + 2u && address - (r->cursor + 2u) < 2) {
        *value = (uint8_t)(r->mask >> (8u * (address - r->cursor - 2u)));
        return true;
    }
    if (address >= pointer && address - pointer < 4) {
        *value = (uint8_t)(r->target >> (8u * (address - pointer)));
        return true;
    }
    if (address == r->cursor) {
        *value = 0;
        return true;
    }
    if (address == r->cursor + 1u) {
        *value = 10;
        return true;
    }
    if (address == aligned(r) || address == aligned(r) + 1u) {
        assert(cancel->mask == r->mask && cancel->script == r->target);
        assert(r->game->combat.players[r->slot].script == r->cursor);
        *value = address == aligned(r) ? 7 : 1;
        return true;
    }
    assert(0 && "unreached input");
    return false;
}

static void init(KiGame *g, unsigned slot, uint32_t cursor) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->combat.players[slot] =
        (KiCombatState){.script = cursor, .timer_q8 = 100, .frame = 9, .active = 1};
    g->combat.cancels[slot] =
        (KiCancelState){.mask = 0x5678, .pressed = 0x1234, .script = 0xaabbccdd};
    g->simulation.fighters[slot].script_rate = 320;
    g->combat.commands[slot].pending = 23;
    g->combat.guards[slot].active = 1;
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned total = 0;
    uint32_t slot, cursor, mask, target, failure, local, post_mask, post_target, pc, missing;
    while (fscanf(f,
                  "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32 " %" SCNx32 " %" SCNx32,
                  &slot, &cursor, &mask, &target, &failure, &local, &post_mask, &post_target, &pc,
                  &missing) == 10) {
        KiGame g, expected;
        init(&g, slot, cursor);
        expected = g;
        Reader r = {.game = &g,
                    .slot = slot,
                    .cursor = cursor,
                    .mask = mask,
                    .target = target,
                    .missing = missing ? missing : UINT32_MAX};
        KiCombatVmReadContext c = {read_script, &r};
        uint32_t result = cursor, source = 0, bad = 0xdeadbeef;
        bool ok = vm_cancel_register(&g.combat, slot, &c, &result, &source, &bad);
        assert(ok == (failure == UINT32_MAX) && result == local);
        assert(source == (failure == 0 ? 0x88006b8cu : 0x88006ba0u));
        assert(bad == (ok ? 0xdeadbeef : missing));
        expected.combat.cancels[slot].mask = post_mask;
        expected.combat.cancels[slot].script = post_target;
        same(&g, &expected);
        assert(r.calls == (failure == 0 ? 1 : failure == 1 ? 3 : 6));
        assert(r.addresses[0] == cursor + 2);
        if (failure != 0) {
            assert(r.addresses[1] == cursor + 3 && r.addresses[2] == aligned(&r) - 4);
        }
        ++total;
    }
    assert(feof(f) && !fclose(f) && total == 336);
    puts("CANCEL10 336original-word complete/partial contexts exactcodec/owners/order PASS");
}

static KiCombatVmResult run(KiGame *g, Reader *r) {
    KiCombatVmReadContext c = {read_script, r};
    KiCombatVmResult d;
    KiInput i = {0};
    advance_fighter_script_run(&g->combat, NULL, &g->simulation, r->slot, &i, true, &c, &d);
    return d;
}

static void phases(void) {
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned align = 0; align <= 2; align += 2) {
            uint32_t cursor = 0x880a1000u + align, pointer = ((cursor + 10u) & ~3u) - 4u;
            for (unsigned fail = 0; fail < 7; ++fail) {
                KiGame g, pre, expected, restored, fresh;
                init(&g, slot, cursor);
                pre = g;
                uint32_t missing = fail < 2   ? cursor + 2u + fail
                                   : fail < 6 ? pointer + fail - 2u
                                              : UINT32_MAX;
                Reader r = {.game = &g,
                            .slot = slot,
                            .cursor = cursor,
                            .mask = 0xff80,
                            .target = 0x880a2000,
                            .missing = missing};
                KiCombatVmResult d = run(&g, &r);
                expected = pre;
                ++expected.combat.players[slot].age;
                if (fail >= 2) {
                    expected.combat.cancels[slot].mask = r.mask;
                }
                if (fail < 6) {
                    uint32_t pc = fail < 2 ? 0x88006b8cu : 0x88006ba0u;
                    expected.combat.players[slot].error = pc;
                    assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                           d.source_address == pc && d.read_address == missing);
                    assert(d.local_cursor == (fail < 2 ? cursor : aligned(&r)) &&
                           d.stored_script == cursor);
                    assert(r.calls == fail + 3u && vm_source_support_stop(pc));
                    same(&g, &expected);
                    unsigned calls = r.calls;
                    KiGame stopped = g;
                    d = run(&g, &r);
                    assert(d.status == KI_COMBAT_VM_LATCHED && r.calls == calls);
                    same(&g, &stopped);
                } else {
                    expected.combat.cancels[slot].script = r.target;
                    expected.combat.players[slot].script = aligned(&r) + 2u;
                    expected.combat.players[slot].frame = 7;
                    expected.combat.players[slot].timer_q8 = 48;
                    assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified && r.calls == 10);
                    same(&g, &expected);
                }
                uint8_t w[KI_GAME_STATE_CAPACITY];
                size_t n = ki_game_save(&pre, w, sizeof w);
                assert(n && ki_game_load(&restored, w, n));
                same(&restored, &pre);
                fresh = pre;
                Reader rr = r, fr = r;
                rr.game = &restored;
                fr.game = &fresh;
                rr.calls = fr.calls = 0;
                rr.missing = fr.missing = UINT32_MAX;
                KiCombatVmResult rd = run(&restored, &rr), fd = run(&fresh, &fr);
                assert(rd.status == fd.status && rd.local_cursor == fd.local_cursor &&
                       rd.stored_script == fd.stored_script && rd.reads_qualified &&
                       fd.reads_qualified);
                same(&restored, &fresh);
            }
        }
    }
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned offset = 1; offset <= 3; offset += 2) {
            KiGame g, pre;
            uint32_t cursor = 0x880a1000u + offset;
            init(&g, slot, cursor);
            pre = g;
            Reader r = {.game = &g,
                        .slot = slot,
                        .cursor = cursor,
                        .mask = 0xffff,
                        .target = 0x880a2000,
                        .missing = UINT32_MAX};
            KiCombatVmReadContext c = {read_script, &r};
            uint32_t local = cursor, pc = 0, bad = 0;
            assert(!vm_cancel_register(&g.combat, slot, &c, &local, &pc, &bad));
            assert(pc == 0x88006b8cu && bad == cursor + 2u && local == cursor && !r.calls);
            same(&g, &pre);
            KiCombatVmResult d = run(&g, &r);
            assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                   d.source_address == pc && d.read_address == bad && r.calls == 2 &&
                   d.local_cursor == cursor && d.stored_script == cursor);
            ++pre.combat.players[slot].age;
            pre.combat.players[slot].error = pc;
            same(&g, &pre);
        }
    }
    /* A failed halfword leaves the caller's local output untouched. */
    KiGame g;
    init(&g, 0, 0x880a1000);
    Reader r = {.game = &g, .cursor = 0x880a1000, .mask = 0xffff, .missing = 0x880a1003};
    KiCombatVmReadContext c = {read_script, &r};
    uint16_t half = 0x1234;
    uint32_t missing = 0;
    assert(!vm_read_half(&c, r.cursor + 2, &half, &missing) && half == 0x1234 &&
           missing == r.missing);
    puts("CANCEL10 bothslots/alignments sixatomic-byte failures latch/restore/frame continuation "
         "PASS");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    phases();
    puts("CANCEL10 bounded source10 registration PASS; fullVM/idle/Count open");
    return 0;
}
