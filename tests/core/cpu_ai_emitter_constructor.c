/* Standalone checked construction/opcode64, no VM or live blood scheduling.
 * CLI: immutable effect bank, original-word native-corpus.txt. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    OWNER,
    KIND,
    DEF,
    BONE,
    MODE,
    CHAIN,
    DC21,
    FULL,
    OVERRIDE,
    OVERRIDE_COUNT,
    CURSOR,
    CHILD,
    TYPE,
    SPEED,
    DX,
    DZ,
    OFFX,
    OFFY,
    PALETTE,
    DECAY,
    VY,
    SCRIPT,
    SPREAD,
    ANGLES,
    COUNT,
    VICTIM,
    CTOR_COUNT,
    CHAIN_AFTER,
    FIELDS
};

enum {
    FAIL_NONE,
    FAIL_PALETTE,
    FAIL_GATE,
    FAIL_MODE,
    FAIL_CHAIN,
    FAIL_WRITE,
    FAIL_DEF,
    FAIL_BONE,
    FAIL_COUNT
};

typedef struct {
    KiEffectsState *pool;
    KiEffectsState before;
    const uint32_t *row;
    uint8_t chain;
    unsigned fail, palettes, gates, modes, chains, writes, script_reads;
    unsigned offsets[3];
} Context;

static int16_t half(uint32_t u) {
    uint16_t h = (uint16_t)u;
    int16_t v;
    memcpy(&v, &h, 2);
    return v;
}

static int32_t word(uint32_t u) {
    int32_t v;
    memcpy(&v, &u, 4);
    return v;
}

static int8_t byte(uint32_t u) {
    uint8_t b = (uint8_t)u;
    int8_t v;
    memcpy(&v, &b, 1);
    return v;
}

static KiEffect child(const uint32_t *r, bool overridden) {
    KiEffect e;
    memset(&e, 0, sizeof e);
    e.type = r[TYPE];
    e.speed = half(r[SPEED]);
    e.dx = half(r[DX]);
    e.dz = half(r[DZ]);
    e.offset_x = byte(r[OFFX]);
    e.offset_y = (uint8_t)r[OFFY];
    e.palette = r[PALETTE];
    e.decay = (uint16_t)r[DECAY];
    e.vy = word(r[VY]);
    e.script = r[SCRIPT];
    e.spread_speed = (uint8_t)r[SPREAD];
    e.spread_y = (uint8_t)(r[SPREAD] >> 8);
    e.angle_min = (uint8_t)r[ANGLES];
    e.angle_max = (uint8_t)(r[ANGLES] >> 8);
    e.count = r[overridden ? COUNT : CTOR_COUNT];
    e.victim = r[VICTIM];
    return e;
}

static void phase(Context *c, unsigned at) {
    KiEffectsState expected = c->before;
    KiEffect e = child(c->row, false);
    if (at <= 2) {
        KiEffect p;
        memset(&p, 0, sizeof p);
        p.speed = e.speed;
        p.dx = e.dx;
        p.dz = e.dz;
        p.offset_x = e.offset_x;
        p.offset_y = e.offset_y;
        e = p;
    } else if (at == 3) {
        e.count = 0;
        e.victim = 0;
    }
    expected.actors[c->row[CHILD]] = e;
    assert(!memcmp(&expected, c->pool, sizeof expected));
}

static bool palette(void *opaque, unsigned player, uint8_t *out) {
    Context *c = opaque;
    ++c->palettes;
    assert(player == c->row[OWNER] && !c->gates && !c->modes && !c->chains);
    phase(c, 1);
    *out = c->fail == FAIL_PALETTE ? 0xed : 0xa5;
    return c->fail != FAIL_PALETTE;
}

static bool gate(void *opaque, uint8_t *out) {
    Context *c = opaque;
    ++c->gates;
    assert(c->palettes == 1 && !c->modes && !c->chains);
    phase(c, 2);
    *out = c->fail == FAIL_GATE ? 0xed : (uint8_t)c->row[DC21];
    return c->fail != FAIL_GATE;
}

static bool mode(void *opaque, uint8_t *out) {
    Context *c = opaque;
    ++c->modes;
    assert(c->palettes == 1 && !c->chains);
    phase(c, 3);
    *out = c->fail == FAIL_MODE ? 0xed : (uint8_t)c->row[MODE];
    return c->fail != FAIL_MODE;
}

static bool chain(void *opaque, uint8_t *out) {
    Context *c = opaque;
    ++c->chains;
    assert(c->modes == 1 && c->row[MODE] == 3);
    phase(c, 3);
    *out = c->fail == FAIL_CHAIN ? 0xed : c->chain;
    return c->fail != FAIL_CHAIN;
}

static bool clear(void *opaque, uint8_t value) {
    Context *c = opaque;
    ++c->writes;
    assert(!value && !c->script_reads && !c->palettes &&
           !memcmp(&c->before, c->pool, sizeof c->before));
    if (c->fail == FAIL_WRITE) {
        return false;
    }
    c->chain = value;
    return true;
}

static bool script(void *opaque, uint32_t address, uint8_t *out) {
    Context *c = opaque;
    uint32_t off = address - c->row[CURSOR];
    assert(c->writes == 1 && !c->chain && c->script_reads < 3 && off == c->script_reads + 2);
    c->offsets[c->script_reads++] = off;
    unsigned fail = off == 2 ? FAIL_DEF : off == 3 ? FAIL_BONE : FAIL_COUNT;
    if (off < 4) {
        assert(!memcmp(c->pool, &c->before, sizeof c->before));
    } else {
        phase(c, 4);
    }
    *out = c->fail == fail ? 0xed
                           : (uint8_t)c->row[off == 2   ? DEF
                                             : off == 3 ? BONE
                                                        : OVERRIDE_COUNT];
    return c->fail != fail;
}

static void init(KiGame *g, const uint32_t *r) {
    unsigned character = ki_character_native(r[KIND]);
    assert(character < KI_REGULAR_CHARACTER_COUNT);
    assert(ki_game_reset_players(g, r[OWNER] ? KI_CHARACTER_COMBO : character,
                                 r[OWNER] ? character : KI_CHARACTER_FULGORE, 0));
    for (unsigned i = 2; i < 32; ++i) {
        g->effects.actors[i].type = r[FULL] ? 1 : 0;
        g->effects.actors[i].decay = 0x5555;
        g->effects.actors[i].word_5c = 0x77777777;
    }
    g->effects.active = 23;
    g->effects.peak = 31;
}

static Context context(KiGame *g, const uint32_t *r) {
    Context c = {.pool = &g->effects, .before = g->effects, .row = r, .chain = (uint8_t)r[CHAIN]};
    return c;
}

static KiEffectEmitterConstructBorrow borrowed(Context *c) {
    KiEffectEmitterConstructBorrow b = {0x87654321, 0xfedcba98, palette, gate, mode, chain, c};
    return b;
}

static KiEffectEmitterOpcode64Borrow wrapper(Context *c, KiEffectEmitterConstructBorrow *b) {
    KiEffectEmitterOpcode64Borrow w = {b, clear, c, script, c};
    return w;
}

static void expected(Context *c, bool overridden) {
    KiEffectsState e = c->before;
    e.actors[c->row[CHILD]] = child(c->row, overridden);
    assert(!memcmp(&e, c->pool, sizeof e));
}

static void run(KiGame *g, const uint8_t *bank, Context *c) {
    const uint32_t *r = c->row;
    KiSimulation before = g->simulation;
    KiEffectEmitterConstructBorrow b = borrowed(c);
    if (r[MODE] != 3) {
        b.read_chain = NULL;
    }
    if (r[KIND] == 5 || r[KIND] == 7 || (r[PALETTE] != 68 && r[PALETTE] != 255)) {
        b.read_dc21 = NULL;
    }
    if (r[OVERRIDE]) {
        KiEffectEmitterOpcode64Borrow w = wrapper(c, &b);
        KiEffectEmitterOpcode64Result x = ki_effects_emitter_opcode64_checked(
            &g->effects, bank, &g->simulation, r[OWNER], r[CURSOR], &w);
        assert(x.status == KI_EFFECT_OPCODE64_COMPLETE &&
               x.constructor.status == KI_EFFECT_CONSTRUCTED && x.constructor.child_allocated &&
               x.constructor.child_slot == r[CHILD]);
        assert(!x.source_address && !x.read_address && x.next_script == r[CURSOR] + 6u &&
               x.resume_source_address == 0x880067a8u && c->writes == 1 && c->script_reads == 3 &&
               !c->chain);
    } else {
        KiEffectEmitterConstructResult x = ki_effects_emitter_construct_checked(
            &g->effects, bank, &g->simulation, r[OWNER], (uint8_t)r[DEF], (uint8_t)r[BONE], &b);
        assert(x.status == KI_EFFECT_CONSTRUCTED && x.child_allocated && x.child_slot == r[CHILD] &&
               !x.source_address && !x.read_address && !c->writes && !c->script_reads);
    }
    assert(c->palettes == 1 && c->modes == 1 && c->chains == (r[MODE] == 3) &&
           c->chain == r[CHAIN_AFTER]);
    expected(c, r[OVERRIDE] != 0);
    assert(!memcmp(&before, &g->simulation, sizeof before));
}

static void codec(const KiGame *a, KiGame *b) {
    uint8_t data[KI_GAME_STATE_CAPACITY], back[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, data, sizeof data);
    assert(n == 94912 && ki_game_load(b, data, n) && ki_game_save(b, back, sizeof back) == n &&
           !memcmp(data, back, n));
}

static void reader_failures(const uint8_t *bank, const uint32_t *r) {
    assert(!r[OVERRIDE] && r[MODE] == 3 && r[KIND] == 2 && r[DC21] == 255);
    for (unsigned which = FAIL_PALETTE; which <= FAIL_CHAIN; ++which) {
        for (unsigned missing = 0; missing < 2; ++missing) {
            KiGame g;
            init(&g, r);
            Context c = context(&g, r);
            c.fail = missing ? FAIL_NONE : which;
            KiEffectEmitterConstructBorrow b = borrowed(&c);
            if (missing) {
                if (which == FAIL_PALETTE) {
                    b.read_body_palette = NULL;
                } else if (which == FAIL_GATE) {
                    b.read_dc21 = NULL;
                } else if (which == FAIL_MODE) {
                    b.read_dc20 = NULL;
                } else {
                    b.read_chain = NULL;
                }
            }
            KiEffectEmitterConstructResult x = ki_effects_emitter_construct_checked(
                &g.effects, bank, &g.simulation, r[OWNER], (uint8_t)r[DEF], (uint8_t)r[BONE], &b);
            static const uint32_t pcs[] = {0, 0x8800a434u, 0x8800a45cu, 0x8800a4acu, 0x8800a4bcu};
            static const KiEffectEmitterConstructStatus statuses[] = {
                KI_EFFECT_CONSTRUCT_BAD_CONTEXT, KI_EFFECT_CONSTRUCT_MISSING_PALETTE,
                KI_EFFECT_CONSTRUCT_MISSING_DC21, KI_EFFECT_CONSTRUCT_MISSING_DC20,
                KI_EFFECT_CONSTRUCT_MISSING_CHAIN};
            assert(x.status == statuses[which] && x.source_address == pcs[which] &&
                   x.child_allocated && x.child_slot == r[CHILD] && c.chain == r[CHAIN]);
            phase(&c, which <= FAIL_GATE ? 1 : 3);
            g.effects = c.before;
            c = context(&g, r);
            run(&g, bank, &c);
        }
    }
}

static void wrapper_failures(const uint8_t *bank, const uint32_t *r) {
    assert(r[OVERRIDE] && r[MODE] == 3);
    for (unsigned which = FAIL_WRITE; which <= FAIL_COUNT; ++which) {
        KiGame g;
        init(&g, r);
        Context c = context(&g, r);
        c.fail = which;
        KiEffectEmitterConstructBorrow b = borrowed(&c);
        KiEffectEmitterOpcode64Borrow w = wrapper(&c, &b);
        KiEffectEmitterOpcode64Result x = ki_effects_emitter_opcode64_checked(
            &g.effects, bank, &g.simulation, r[OWNER], r[CURSOR], &w);
        static const uint32_t pcs[] = {0x88007bb8u, 0x88007bbcu, 0x88007bc4u, 0x88007bc8u};
        assert(x.source_address == pcs[which - FAIL_WRITE] && !x.next_script &&
               !x.resume_source_address);
        if (which == FAIL_WRITE) {
            assert(x.status == KI_EFFECT_OPCODE64_MISSING_CHAIN_STORE && c.chain == r[CHAIN] &&
                   !c.script_reads && !x.constructor.child_allocated &&
                   !memcmp(&g.effects, &c.before, sizeof c.before));
        } else {
            assert(x.status == KI_EFFECT_OPCODE64_MISSING_SCRIPT_BYTE && !c.chain);
            if (which == FAIL_COUNT) {
                assert(x.constructor.status == KI_EFFECT_CONSTRUCTED &&
                       x.constructor.child_allocated);
                phase(&c, 4);
            } else {
                assert(!x.constructor.child_allocated &&
                       !memcmp(&g.effects, &c.before, sizeof c.before));
            }
        }
        g.effects = c.before;
        c = context(&g, r);
        run(&g, bank, &c);
    }
}

static void domains(const uint8_t *bank, const uint32_t *r) {
    /* Former semantic bounds now admit exact backed aliases and Eyedol.
     * Keep real source-byte holes and invalid identity stops independently. */
    for (unsigned which = 0; which < 3; ++which) {
        KiGame g;
        init(&g, r);
        if (which == 1) {
            g.simulation.fighters[r[OWNER]].character = KI_CHARACTER_JAGO;
        }
        if (which == 2) {
            g.simulation.fighters[r[OWNER]].character = 255;
        }
        Context c = context(&g, r);
        KiEffectEmitterConstructBorrow b = borrowed(&c);
        KiEffectEmitterConstructResult x = ki_effects_emitter_construct_checked(
            &g.effects, bank, &g.simulation, r[OWNER], which == 0 ? 40 : (uint8_t)r[DEF],
            which == 1 ? 17 : (uint8_t)r[BONE], &b);
        assert(x.child_allocated && x.child_slot == r[CHILD] && !c.palettes && !c.gates &&
               !c.modes && !c.chains && c.chain == r[CHAIN]);
        if (which == 0) {
            assert(x.status == KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION &&
                   x.source_address == 0x8800a3e4u && x.read_address == 0x880343bau);
            KiEffect z;
            memset(&z, 0, sizeof z);
            assert(!memcmp(&z, &g.effects.actors[r[CHILD]], sizeof z));
        } else {
            assert(x.source_address == (which == 2 ? 0x8800a400u : 0x8800a420u));
            assert(x.status == (which == 2 ? KI_EFFECT_CONSTRUCT_UNBOUND_CHARACTER
                                           : KI_EFFECT_CONSTRUCT_UNSUPPORTED_ANATOMY));
            assert(x.read_address == (which == 2 ? 0x8808bc00u + r[OWNER] * 256u : 0x88034417u));
            KiEffect e;
            memset(&e, 0, sizeof e);
            e.speed = half(r[SPEED]);
            e.dx = half(r[DX]);
            e.dz = half(r[DZ]);
            assert(!memcmp(&e, &g.effects.actors[r[CHILD]], sizeof e));
        }
    }
    KiGame g;
    init(&g, r);
    g.effects.actors[2].type = 256;
    Context c = context(&g, r);
    KiEffectEmitterConstructBorrow b = borrowed(&c);
    KiEffectEmitterConstructResult x = ki_effects_emitter_construct_checked(
        &g.effects, bank, &g.simulation, r[OWNER], (uint8_t)r[DEF], (uint8_t)r[BONE], &b);
    assert(x.status == KI_EFFECT_CONSTRUCT_UNREPRESENTABLE_BYTE &&
           x.source_address == 0x88005400u && !x.child_allocated &&
           !memcmp(&g.effects, &c.before, sizeof c.before));
    x = ki_effects_emitter_construct_checked(&g.effects, bank, &g.simulation, 2, 0, 0, &b);
    assert(x.status == KI_EFFECT_CONSTRUCT_BAD_CONTEXT && !x.child_allocated);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && fclose(f) == 0);
    f = fopen(argv[2], "r");
    assert(f);
    uint32_t r[FIELDS], sample[FIELDS] = {0}, op[FIELDS] = {0};
    unsigned n = 0, restores = 0;
    while (fscanf(f, "%u", &r[0]) == 1) {
        for (unsigned i = 1; i < FIELDS; ++i) {
            assert(fscanf(f, "%u", &r[i]) == 1);
        }
        KiGame g, resumed;
        init(&g, r);
        if (n % 32 == 0) {
            codec(&g, &resumed);
        }
        Context c = context(&g, r);
        run(&g, bank, &c);
        if (n % 32 == 0) {
            KiGame noise;
            init(&noise, r);
            noise.effects.rng = 0xdeadbeef;
            Context nc = context(&noise, r);
            run(&noise, bank, &nc);
            Context rc = context(&resumed, r);
            run(&resumed, bank, &rc);
            uint8_t a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
            size_t size = ki_game_save(&g, a, sizeof a);
            assert(ki_game_save(&resumed, b, sizeof b) == size && !memcmp(a, b, size) &&
                   c.chain == rc.chain);
            codec(&g, &resumed);
            ++restores;
        }
        if (!r[OVERRIDE] && r[OWNER] == 1 && r[KIND] == 2 && r[MODE] == 3 && r[DC21] == 255 &&
            r[BONE] == 0) {
            memcpy(sample, r, sizeof sample);
        }
        if (r[OVERRIDE] && r[OWNER] == 1 && r[MODE] == 3 && !r[FULL] && r[DEF] == 0 &&
            r[OVERRIDE_COUNT] == 255 && r[CURSOR] == 0x88050000u) {
            memcpy(op, r, sizeof op);
        }
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 322 && sample[KIND] == 2 &&
           op[OVERRIDE]);
    reader_failures(bank, sample);
    wrapper_failures(bank, op);
    domains(bank, sample);
    free(bank);
    printf("checked construct/opcode64: %u original "
           "endpoints/10regularrows/definition0/rawpairedbytes/wrappedcursor, late poisoned "
           "read/write and domain stops, %u restored/interleaved standalone calls PASS; no live "
           "blood scheduling\n",
           n, restores);
    return 0;
}
