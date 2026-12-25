/* Checked source47 canonical group byte arithmetic only; no renderer/default. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <inttypes.h>
#define CODE UINT32_C(0x880a1000)

typedef struct {
    unsigned slot, off, old, raw;
    uint32_t pre[2], post[2], local;
} Case;

typedef struct {
    KiGame *g;
    KiGame before;
    Case c;
    uint8_t bytes[6];
    unsigned calls, fail, late;
} Reader;

static Case cases[288];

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

static void init(KiGame *g, const Case *c) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    for (unsigned p = 0; p < 2; ++p) {
        g->combat.players[p].group = c->pre[p];
        g->simulation.fighters[p].crouch_phase_q8 = 0x5678 + p;
        g->simulation.fighters[p].motion_group = 100 + p;
        g->simulation.fighters[p].action_group = 140 + p;
        g->combat.commands[p].charge_count = 0xc0 + p;
    }
    KiCombatState *s = &g->combat.players[c->slot];
    s->script = CODE;
    s->frame = 9;
    s->timer_q8 = 0;
    s->active = 1;
    s->glow = 77;
    s->age = 23;
    g->simulation.fighters[c->slot].script_rate = 256;
    g->combat.guards[c->slot] = (KiGuardState){.block_group = 128, .block_script = 0x12345678};
    g->combat.cancels[c->slot] =
        (KiCancelState){.mask = 0xabcd, .pressed = 0x1234, .script = 0xdeadbeef};
    g->palette_commands = (KiPaletteCommandState){0xabcd1234, 128, 255};
    g->effect_config = (KiEffectConfig){255, 128};
}

static Reader reader(KiGame *g, const Case *c, unsigned fail, unsigned late) {
    Reader r = {.g = g,
                .before = *g,
                .c = *c,
                .bytes = {0, 47, (uint8_t)c->off, (uint8_t)c->raw, 7, 1},
                .fail = fail,
                .late = late};
    return r;
}

static bool program(void *u, uint32_t a, uint8_t *v) {
    Reader *r = u;
    assert(r->calls < 6 && a == CODE + r->calls);
    KiGame e = r->before;
    ++e.combat.players[r->c.slot].age;
    if (r->calls >= 4) {
        for (unsigned p = 0; p < 2; ++p) {
            e.combat.players[p].group = r->c.post[p];
        }
    }
    assert(!memcmp(r->g, &e, sizeof e));
    unsigned n = r->calls++;
    if (n ==
        r->late) { /* Synthetic observation-point mutation, outside immutable provider promise. */
        r->g->combat.players[r->c.slot].group = r->c.pre[r->c.slot];
        r->before.combat.players[r->c.slot].group = r->c.pre[r->c.slot];
    }
    *v = n == r->fail ? 0xee : r->bytes[n];
    return n != r->fail;
}

static KiCombatVmResult run(Reader *r) {
    KiCombatVmReadContext c = {program, r};
    KiCombatVmResult d;
    KiCombatHooks h = {0};
    KiInput in = {.down = true, .up = true, .attacks = 63};
    advance_fighter_script_run(&r->g->combat, &h, &r->g->simulation, r->c.slot, &in, true, &c, &d);
    return d;
}

static void expected(KiGame *e, const Case *c, unsigned fail) {
    ++e->combat.players[c->slot].age;
    if (fail >= 4) {
        for (unsigned p = 0; p < 2; ++p) {
            e->combat.players[p].group = c->post[p];
        }
    }
    KiCombatState *s = &e->combat.players[c->slot];
    if (fail < 6) {
        const uint32_t pc[] = {0x880067a8, 0x880067ac, 0x88007778,
                               0x8800777c, 0x880067a8, 0x880067ac};
        s->error = pc[fail];
        return;
    }
    s->script = CODE + 6;
    s->frame = 7;
    s->timer_q8 = 0;
}

static void equal_result(KiCombatVmResult a, KiCombatVmResult b) {
    assert(a.status == b.status && a.source_address == b.source_address &&
           a.read_address == b.read_address && a.local_cursor == b.local_cursor &&
           a.stored_script == b.stored_script && a.reads_qualified == b.reads_qualified);
}

static void one(const Case *c, unsigned fail, unsigned late) {
    KiGame g, pre, e, restored, noise;
    init(&g, c);
    if (late < 6) {
        g.combat.players[c->slot].group &= ~(UINT32_C(255) << ((c->off - 0x34) * 8));
    }
    pre = e = g;
    Reader r = reader(&g, c, fail, late);
    KiCombatVmResult d = run(&r);
    expected(&e, c, fail);
    same(&g, &e);
    assert(d.reads_qualified && d.stored_script == g.combat.players[c->slot].script);
    if (fail < 6) {
        assert(d.status == KI_COMBAT_VM_STOPPED &&
               d.source_address == e.combat.players[c->slot].error &&
               d.read_address == CODE + fail && d.local_cursor == (fail < 4 ? CODE : CODE + 4) &&
               r.calls == fail + 1);
        KiGame stopped = g;
        unsigned reads = r.calls;
        KiCombatVmResult latched = run(&r);
        assert(latched.status == KI_COMBAT_VM_LATCHED && r.calls == reads);
        same(&g, &stopped);
    } else {
        assert(d.status == KI_COMBAT_VM_RETURNED && d.local_cursor == CODE + 6 && r.calls == 6 &&
               !g.combat.players[c->slot].error);
    }
    restore(&pre, &restored);
    Case nc = *c;
    nc.slot ^= 1;
    nc.off = 0x34;
    nc.raw = 1;
    nc.old = 254;
    nc.pre[0] = 0x555501fe;
    nc.pre[1] = 0x777703fe;
    nc.post[0] = nc.pre[0];
    nc.post[1] = nc.pre[1];
    nc.post[nc.slot] = (nc.pre[nc.slot] & ~255u) | 255u;
    init(&noise, &nc);
    Reader nr = reader(&noise, &nc, 6, 6);
    assert(run(&nr).status == KI_COMBAT_VM_RETURNED);
    Reader rr = reader(&restored, c, fail, late);
    equal_result(d, run(&rr));
    same(&restored, &e);
    restore(&g, &restored);
    same(&restored, &e);
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    char marker[32];
    unsigned n;
    assert(fscanf(f, "%31s %u", marker, &n) == 2 && !strcmp(marker, "GROUP47_SOURCE_V1") &&
           n == 288);
    for (unsigned i = 0; i < n; ++i) {
        Case *c = &cases[i];
        assert(fscanf(f, "%x%x%x%x%" SCNx32 "%" SCNx32 "%" SCNx32 "%" SCNx32 "%" SCNx32, &c->slot,
                      &c->off, &c->old, &c->raw, &c->pre[0], &c->pre[1], &c->post[0], &c->post[1],
                      &c->local) == 9);
        assert(c->slot < 2 && c->off >= 0x34 && c->off <= 0x37 && c->old < 256 && c->raw < 256 &&
               c->local == 0x88070004);
        KiGame g, e;
        init(&g, c);
        e = g;
        assert(vm_group34_add(&g.combat, c->slot, c->off, c->raw) == 1);
        for (unsigned p = 0; p < 2; ++p) {
            e.combat.players[p].group = c->post[p];
        }
        same(&g, &e);
        one(c, 6, 6);
    }
    unsigned tail;
    assert(fscanf(f, "%x", &tail) == EOF && feof(f) && !fclose(f));
    puts("GROUP47 288original signed/unsigned/floor/wrap+fullVM/canonical-before-nextread/codec "
         "PASS");
}

static void partials(void) {
    unsigned n = 0;
    for (unsigned i = 31; i < 288; i += 36) {
        for (unsigned fail = 0; fail < 6; ++fail) {
            one(&cases[i], fail, 6);
            ++n;
        }
    }
    assert(n == 48);
    puts("GROUP47 48partial/falsepoison/earlystore/old20/age/latch/restore PASS");
}

static void late(void) {
    unsigned n = 0;
    for (unsigned i = 31; i < 288; i += 36) {
        for (unsigned point = 2; point < 4; ++point) {
            one(&cases[i], 6, point);
            ++n;
        }
    }
    assert(n == 16);
    puts("GROUP47 16synthetic-late-owner-observation probes; notnatural/immutable-provider "
         "evidence PASS");
}

static void outside(void) {
    KiCombatRuntime r = {0}, pre;
    const unsigned off[] = {0, 0x20, 0x33, 0x38, 0x48, 0x49, 0xbb, 0xff};
    r.players[0].group = 0xabcd000b;
    r.players[1].group = 0x12345678;
    pre = r;
    unsigned n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned i = 0; i < sizeof off / sizeof *off; ++i) {
            assert(vm_group34_add(&r, p, off[i], 255) == 0 && !memcmp(&r, &pre, sizeof r));
            ++n;
        }
    }
    assert(n == 16);
    puts("GROUP47 16outside-owner helper probes noBB/raw48/default/getter/render authority PASS");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    partials();
    late();
    outside();
    puts("GROUP47_PASS 288source+48partial+16synthetic no_schema/default/legacy/getter/render");
    return 0;
}
