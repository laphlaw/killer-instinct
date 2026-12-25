/* New checked34 width family; no raw48, getter, display or renderer binding. */
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>
#include <inttypes.h>
#define CODE UINT32_C(0x880a1000)

typedef struct {
    unsigned slot, op, off, value;
    uint32_t pre[2], post[2], local;
} Case;

typedef struct {
    KiGame *g;
    KiGame before;
    Case c;
    uint8_t bytes[6];
    unsigned calls, fail;
    bool store;
} Reader;

static Case cases[180];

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

static Reader reader(KiGame *g, const Case *c, unsigned fail, bool store) {
    Reader r = {.g = g,
                .before = *g,
                .c = *c,
                .bytes = {0, (uint8_t)c->op, (uint8_t)c->off, (uint8_t)c->value, 7, 1},
                .fail = fail,
                .store = store};
    return r;
}

static bool program(void *u, uint32_t a, uint8_t *v) {
    Reader *r = u;
    assert(r->calls < 6 && a == CODE + r->calls);
    KiGame e = r->before;
    ++e.combat.players[r->c.slot].age;
    if (r->store && r->calls >= 4) {
        for (unsigned p = 0; p < 2; ++p) {
            e.combat.players[p].group = r->c.post[p];
        }
    }
    assert(!memcmp(r->g, &e, sizeof e));
    unsigned n = r->calls++;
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

static void expected(KiGame *e, const Case *c, unsigned fail, bool store, bool bad) {
    ++e->combat.players[c->slot].age;
    if (store && fail >= 4) {
        for (unsigned p = 0; p < 2; ++p) {
            e->combat.players[p].group = c->post[p];
        }
    }
    KiCombatState *s = &e->combat.players[c->slot];
    if (bad) {
        s->error = 0x8800682c;
        return;
    }
    if (fail < 6) {
        uint32_t pc = fail == 0   ? 0x880067a8
                      : fail == 1 ? 0x880067ac
                      : fail == 2 ? (c->op == 1    ? 0x8800681c
                                     : c->op == 18 ? 0x88006d20
                                                   : 0x88007610)
                      : fail == 3 ? (c->op == 1    ? 0x88006820
                                     : c->op == 18 ? 0x88006d24
                                                   : 0x88007628)
                      : fail == 4 ? 0x880067a8
                                  : 0x880067ac;
        s->error = pc;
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

static void one(const Case *c, unsigned fail, bool bad) {
    KiGame g, pre, e, restored, noise;
    init(&g, c);
    pre = e = g;
    Reader r = reader(&g, c, fail, !bad);
    KiCombatVmResult d = run(&r);
    expected(&e, c, fail, !bad, bad);
    same(&g, &e);
    assert(d.reads_qualified && d.stored_script == g.combat.players[c->slot].script);
    if (bad) {
        assert(d.status == KI_COMBAT_VM_STOPPED && d.source_address == 0x8800682c &&
               d.read_address == 0x8808bc00 + c->slot * 256 + c->off && d.local_cursor == CODE &&
               r.calls == 4 && vm_source_support_stop(d.source_address));
    } else if (fail < 6) {
        assert(d.status == KI_COMBAT_VM_STOPPED &&
               d.source_address == e.combat.players[c->slot].error &&
               d.read_address == CODE + fail && d.local_cursor == (fail < 4 ? CODE : CODE + 4) &&
               r.calls == fail + 1);
    } else {
        assert(d.status == KI_COMBAT_VM_RETURNED && d.local_cursor == CODE + 6 && r.calls == 6 &&
               !g.combat.players[c->slot].error);
    }
    if (bad || fail < 6) {
        KiGame stopped = g;
        unsigned reads = r.calls;
        KiCombatVmResult latched = run(&r);
        assert(latched.status == KI_COMBAT_VM_LATCHED && r.calls == reads);
        same(&g, &stopped);
    }
    restore(&pre, &restored);
    Case nc = *c;
    nc.slot ^= 1;
    nc.op = 18;
    nc.off = 0x34;
    nc.value = 11;
    nc.pre[0] = 0x55550100;
    nc.pre[1] = 0x77770300;
    nc.post[0] = nc.pre[0];
    nc.post[1] = nc.pre[1];
    nc.post[nc.slot] = (nc.pre[nc.slot] & ~255u) | 11u;
    init(&noise, &nc);
    Reader nr = reader(&noise, &nc, 6, true);
    assert(run(&nr).status == KI_COMBAT_VM_RETURNED);
    Reader rr = reader(&restored, c, fail, !bad);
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
    assert(fscanf(f, "%31s %u", marker, &n) == 2 && !strcmp(marker, "GROUP34_SOURCE_V1") &&
           n == 180);
    for (unsigned i = 0; i < n; ++i) {
        Case *c = &cases[i];
        assert(fscanf(f, "%x%x%x%x%" SCNx32 "%" SCNx32 "%" SCNx32 "%" SCNx32 "%" SCNx32, &c->slot,
                      &c->op, &c->off, &c->value, &c->pre[0], &c->pre[1], &c->post[0], &c->post[1],
                      &c->local) == 9);
        assert(c->slot < 2 && c->local == 0x88070004u);
        KiGame g, e;
        init(&g, c);
        e = g;
        unsigned target = c->op == 43 ? 1 - c->slot : c->slot;
        assert(vm_group34_store(&g.combat, target, c->op, c->off, c->value) == 1);
        for (unsigned p = 0; p < 2; ++p) {
            e.combat.players[p].group = c->post[p];
        }
        same(&g, &e);
        one(c, 6, false);
    }
    unsigned tail;
    assert(fscanf(f, "%x", &tail) == EOF && feof(f) && !fclose(f));
    puts("GROUP34 180original source store/common+4 +fullVM "
         "canonical-before-nextread/codec/rebind/interleave PASS");
}

static void partials(void) {
    unsigned n = 0;
    for (unsigned i = 0; i < 180; i += 9) {
        for (unsigned fail = 0; fail < 6; ++fail) {
            one(&cases[i], fail, false);
            ++n;
        }
    }
    assert(n == 120);
    puts("GROUP34 120partial reads/falsepoison/earlierstores/stored20/age/latch/restore PASS");
}

static void unsupported(void) {
    unsigned n = 0;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned off = 0x33; off <= 0x37; off += 2) {
            Case c = {.slot = p,
                      .op = 1,
                      .off = off,
                      .value = 255,
                      .pre = {0xabcd1234, 0x9876fedc},
                      .post = {0xabcd1234, 0x9876fedc}};
            one(&c, 6, true);
            ++n;
        }
    }
    assert(n == 6);
    puts("GROUP34 sixodd/crossowner SH stops beforepartialwrite/+4 PASS");
}

static void outside(void) {
    KiCombatRuntime r = {0}, pre;
    const unsigned off[] = {0, 0x20, 0x32, 0x38, 0x50, 0xa4, 0xff};
    r.players[0].group = 0xabcd000b;
    r.players[1].group = 0x12345678;
    pre = r;
    for (unsigned p = 0; p < 2; ++p) {
        for (unsigned op = 0; op < 3; ++op) {
            for (unsigned i = 0; i < sizeof off / sizeof *off; ++i) {
                assert(vm_group34_store(&r, p,
                                        op == 0   ? 1
                                        : op == 1 ? 18
                                                  : 43,
                                        off[i], 255) == 0 &&
                       !memcmp(&r, &pre, sizeof r));
            }
        }
    }
    puts("GROUP34 outsideowned-domain untouched; no47/58/raw48/display/getter authority PASS");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    partials();
    unsupported();
    outside();
    puts("GROUP34_PASS 180source+120partial+6unsupported no_schema/default/legacy/getter/render");
    return 0;
}
