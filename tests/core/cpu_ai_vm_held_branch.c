/* Supplied original-word source5 contexts; no natural program/caller admission. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <inttypes.h>
#include <stdio.h>

typedef struct {
    KiGame *game;
    KiGame before;
    unsigned slot, count, calls, fail;
    uint32_t addresses[12];
    uint8_t values[12];
} Reader;

static void append(Reader *r, uint32_t address, uint8_t value) {
    assert(r->count < 12);
    r->addresses[r->count] = address;
    r->values[r->count++] = value;
}

static bool read_program(void *u, uint32_t address, uint8_t *out) {
    Reader *r = u;
    assert(r->calls < r->count && address == r->addresses[r->calls]);
    assert(!memcmp(r->game, &r->before, sizeof *r->game));
    unsigned n = r->calls++;
    *out = n == r->fail ? 0xee : r->values[n];
    return n != r->fail;
}

static void init(KiGame *g, unsigned slot, uint32_t cursor, uint16_t held) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->combat.players[slot] = (KiCombatState){
        .script = cursor, .timer_q8 = 100, .frame = 9, .group = 17, .flags = 0x24, .active = 1};
    g->simulation.fighters[slot].script_rate = 320;
    g->combat.input.held[slot] = held;
    g->combat.input.pressed[slot] = 0xabcd;
    g->combat.input.samples[slot][0] = 0xdeadffff;
    g->combat.commands[slot].pending = 23;
    g->combat.guards[slot].active = 1;
    g->combat.cancels[slot] =
        (KiCancelState){.mask = 0x5678, .pressed = 0x1234, .script = 0xaabbccdd};
    g->palette_commands = (KiPaletteCommandState){
        .source_cache_359c8 = 0xdeadbeef, .scratch_01 = 0x80, .scratch_49 = 255};
    g->effect_config = (KiEffectConfig){255, 128};
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912 && ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void checkpoint(const KiGame *a, KiGame *b) {
    uint8_t w[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, w, sizeof w);
    assert(n == 94912 && ki_game_load(b, w, n));
    same(a, b);
}

static Reader sequence(KiGame *g, unsigned slot, uint32_t cursor, uint8_t mask, uint32_t target,
                       bool full) {
    Reader r = {.game = g, .before = *g, .slot = slot, .fail = UINT32_MAX};
    if (full) {
        ++r.before.combat.players[slot].age;
        append(&r, cursor, 0);
        append(&r, cursor + 1, 5);
    }
    append(&r, cursor + 2, mask);
    uint32_t aligned = (cursor + 10u) & ~3u;
    bool taken = (g->combat.input.held[slot] & mask) != 0;
    if (taken) {
        for (unsigned i = 0; i < 4; ++i) {
            append(&r, aligned - 4u + i, (uint8_t)(target >> (i * 8)));
        }
    }
    if (full) {
        uint32_t next = taken ? target : aligned;
        append(&r, next, 7);
        append(&r, next + 1, 1);
    }
    return r;
}

static KiCombatVmResult run(Reader *r) {
    KiCombatVmReadContext c = {read_program, r};
    KiCombatVmResult d;
    KiInput input = {.up = true, .attacks = 63};
    advance_fighter_script_run(&r->game->combat, NULL, &r->game->simulation, r->slot, &input, true,
                               &c, &d);
    return d;
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned total = 0, compared = 0, source_only = 0;
    uint32_t slot, cursor, held, mask, target, failure, local, pc, missing;
    while (fscanf(f,
                  "%" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32 " %" SCNx32
                  " %" SCNx32 " %" SCNx32,
                  &slot, &cursor, &held, &mask, &target, &failure, &local, &pc, &missing) == 9) {
        ++total;
        if (failure == 0) {
            assert(pc == 0x880069d4u);
            ++source_only;
            continue;
        }
        KiGame g, pre;
        init(&g, slot, cursor, (uint16_t)held);
        pre = g;
        Reader r = sequence(&g, slot, cursor, (uint8_t)mask, target, false);
        if (failure == 1) {
            r.fail = 0;
        } else if (failure == 2 && (held & mask)) {
            r.fail = 1;
        }
        KiCombatVmReadContext c = {read_program, &r};
        uint32_t got = cursor, source = 0, bad = 0xdeadbeef;
        bool ok = vm_held_branch(&g.combat, slot, &c, &got, &source, &bad);
        assert(ok == (!pc) && got == local);
        assert(source == ((held & mask) && failure != 1 ? 0x880069f0u : 0x880069d8u));
        assert(bad == (ok ? 0xdeadbeef : missing));
        assert(r.calls == (ok ? r.count : r.fail + 1));
        same(&g, &pre);
        ++compared;
    }
    assert(feof(f) && !fclose(f) && total == 1032 && compared == 776 && source_only == 256);
    puts("HELD5 776eligible original-word cases "
         "exactlocal/readorder/codec;256unavailablecanonical-owner source-only goldens retained "
         "PASS");
}

static void phases(void) {
    unsigned cases = 0;
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned align = 0; align < 4; ++align) {
            for (unsigned held_case = 0; held_case < 3; ++held_case) {
                for (unsigned mask_case = 0; mask_case < 2; ++mask_case) {
                    for (unsigned failure = 0; failure < 6; ++failure) {
                        uint32_t cursor = 0x880a1000 + align, target = 0x880a2000,
                                 aligned = (cursor + 10u) & ~3u;
                        uint16_t held = held_case == 0 ? 0 : held_case == 1 ? 0x80 : 0x8000;
                        uint8_t mask = mask_case ? 0x80 : 0;
                        bool taken = (held & mask) != 0;
                        KiGame g, pre, expected, restored, fresh, noise;
                        init(&g, slot, cursor, held);
                        pre = g;
                        Reader r = sequence(&g, slot, cursor, mask, target, true);
                        if (failure == 0) {
                            r.fail = 2;
                        } else if (failure < 5 && taken) {
                            r.fail = 2 + failure;
                        }
                        KiCombatVmResult d = run(&r);
                        expected = pre;
                        ++expected.combat.players[slot].age;
                        bool stopped = r.fail != UINT32_MAX;
                        if (stopped) {
                            uint32_t pc = failure == 0 ? 0x880069d8u : 0x880069f0u;
                            expected.combat.players[slot].error = pc;
                            assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
                                   d.source_address == pc &&
                                   d.read_address == r.addresses[r.fail] &&
                                   d.local_cursor == (failure == 0 ? cursor : aligned) &&
                                   d.stored_script == cursor && r.calls == r.fail + 1 &&
                                   vm_source_support_stop(pc));
                            same(&g, &expected);
                            KiGame latched = g;
                            unsigned calls = r.calls;
                            d = run(&r);
                            assert(d.status == KI_COMBAT_VM_LATCHED && r.calls == calls);
                            same(&g, &latched);
                        } else {
                            uint32_t next = taken ? target : aligned;
                            expected.combat.players[slot].frame = 7;
                            expected.combat.players[slot].script = next + 2;
                            expected.combat.players[slot].timer_q8 = 48;
                            assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                                   d.local_cursor == next + 2 && d.stored_script == next + 2 &&
                                   r.calls == (taken ? 9 : 5));
                            same(&g, &expected);
                        }
                        checkpoint(&pre, &restored);
                        fresh = pre;
                        init(&noise, 1 - slot, 0x880a3000, 0);
                        Reader nr = sequence(&noise, 1 - slot, 0x880a3000, 0x80, target, true);
                        assert(run(&nr).status == KI_COMBAT_VM_RETURNED);
                        KiGame finished = g;
                        Reader rr = sequence(&restored, slot, cursor, mask, target, true),
                               fr = sequence(&fresh, slot, cursor, mask, target, true);
                        KiCombatVmResult rd = run(&rr), fd = run(&fr);
                        assert(rd.status == fd.status && rd.reads_qualified && fd.reads_qualified &&
                               rd.local_cursor == fd.local_cursor &&
                               rd.stored_script == fd.stored_script && rr.calls == fr.calls);
                        same(&restored, &fresh);
                        same(&g, &finished);
                        checkpoint(&g, &restored);
                        same(&g, &restored);
                        ++cases;
                    }
                }
            }
        }
    }
    assert(cases == 288);
    /* A zero target is read successfully, then reaches shared fetch0 without20 store. */
    for (unsigned slot = 0; slot < 2; ++slot) {
        KiGame g, pre;
        init(&g, slot, 0x880a1000, 0x80);
        pre = g;
        Reader r = sequence(&g, slot, 0x880a1000, 0x80, 0, true);
        r.fail = 7;
        KiCombatVmResult d = run(&r);
        assert(d.status == KI_COMBAT_VM_STOPPED && d.reads_qualified &&
               d.source_address == 0x880067a8u && d.read_address == 0 && d.local_cursor == 0 &&
               d.stored_script == 0x880a1000 && r.calls == 8);
        ++pre.combat.players[slot].age;
        pre.combat.players[slot].error = 0x880067a8u;
        same(&g, &pre);
    }
    /* Shared width-reader's output remains atomic even on a failed high byte. */
    for (unsigned fail = 0; fail < 4; ++fail) {
        KiGame g;
        init(&g, 0, 0x880a1000, 0x80);
        Reader r = {.game = &g, .before = g, .fail = fail};
        for (unsigned i = 0; i < 4; ++i) {
            append(&r, 0x880a3000 + i, (uint8_t)(0x12345678u >> (i * 8)));
        }
        KiCombatVmReadContext c = {read_program, &r};
        uint32_t word = 0xaabbccdd, bad = 0;
        assert(!vm_read_word(&c, 0x880a3000, &word, &bad) && word == 0xaabbccdd &&
               bad == 0x880a3000 + fail && r.calls == fail + 1);
    }
    puts("HELD5 "
         "288bothslot/allresidue/atomicbytefailures+followingframe/latch/restore/"
         "interleave;zero-target sharedstop and unchangedatomicword PASS");
}

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8 * i));
    }
}

static void working_owner(void) {
    unsigned cases = 0;
    const uint32_t words[] = {0xabcd0080u, 0x00800000u, 0xffff8000u, 0x8000ffffu};
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned keep = 0; keep < 2; ++keep) {
            for (unsigned n = 0; n < 4; ++n) {
                KiGame g, pre, restored;
                init(&g, slot, 0x880a1000, 0x55);
                put32(g.cpu_ai_output + slot * 4, words[n]);
                ki_combat_history_publish_raw(&g.combat.input, g.cpu_ai_output);
                unsigned sample = (g.combat.input.cursor + 255) & 255;
                assert(g.combat.input.samples[slot][sample] == words[n] &&
                       g.combat.input.held[slot] == (uint16_t)words[n] &&
                       g.combat.input.pressed[slot] == (uint16_t)(words[n] >> 16));
                KiWorkingInputGates gates = {.present = 1u << KI_WORKING_GATE_FINISHING_TYPE,
                                             .finishing_type = keep ? 0x5a : 1};
                KiWorkingInputToken token =
                    ki_combat_input_admit_raw(&g.combat.input, g.cpu_ai_output, slot, &gates);
                assert(token.saved_word == words[n] &&
                       token.selection.disposition ==
                           (keep ? KI_WORKING_KEEP : KI_WORKING_REPLACE) &&
                       ki_combat_input_freeze_gate_raw(&token, 0) == KI_WORKING_PHASE_BODY);
                uint16_t current = keep ? (uint16_t)words[n] : 0;
                assert(g.combat.input.held[slot] == current &&
                       g.combat.input.samples[slot][sample] == words[n]);
                pre = g;
                checkpoint(&pre, &restored);
                Reader r = sequence(&g, slot, 0x880a1000, 0x80, 0x880a2000, true),
                       rr = sequence(&restored, slot, 0x880a1000, 0x80, 0x880a2000, true);
                KiCombatVmResult d = run(&r), rd = run(&rr);
                uint32_t next = current & 0x80 ? 0x880a2000 : 0x880a1008;
                assert(d.status == KI_COMBAT_VM_RETURNED && d.reads_qualified &&
                       d.local_cursor == next + 2 && rd.status == d.status &&
                       rd.local_cursor == d.local_cursor);
                same(&g, &restored);
                assert(g.combat.input.held[slot] == current &&
                       g.combat.input.samples[slot][sample] == words[n]);
                KiWorkingInputToken other = token;
                ki_combat_input_exit_normal_raw(&g.combat.input, g.cpu_ai_output, &token);
                ki_combat_input_exit_normal_raw(&restored.combat.input, restored.cpu_ai_output,
                                                &other);
                assert(token.phase == KI_WORKING_PHASE_RESTORED &&
                       g.combat.input.held[slot] == (uint16_t)words[n] &&
                       g.combat.input.pressed[slot] == (uint16_t)(words[n] >> 16) &&
                       g.combat.input.samples[slot][sample] == words[n]);
                same(&g, &restored);
                ++cases;
            }
        }
    }
    assert(cases == 16);
    puts("HELD5 16actualrawpublish/workingkeep-replace/VM-before-restore ownership boundaries "
         "withhistorical+pressed canaries PASS;conditioned caller only");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    phases();
    working_owner();
    puts("HELD5 source5-only checked repair PASS;legacy/default/caller/fullVM/Count acceptance "
         "separate");
    return 0;
}
