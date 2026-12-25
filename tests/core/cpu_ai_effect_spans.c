/* Exact immutable byte-span constructor admission, standalone (no blood tick).
 * CLI: bank, original-word native-corpus.txt. */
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
    WRAP,
    OVERRIDE,
    CURSOR,
    STATUS,
    PC,
    ADDRESS,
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
    PALS,
    GATES,
    MODES,
    CHAINS,
    CTORCOUNT,
    FINALCHAIN,
    FIELDS
};

typedef struct {
    KiEffectsState *pool;
    KiEffectsState before;
    const uint32_t *row;
    uint8_t chain;
    unsigned pals, gates, modes, chains, writes, script_reads;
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

static KiEffect child(const uint32_t *r, bool constructor) {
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
    e.count = r[constructor ? CTORCOUNT : COUNT];
    e.victim = r[VICTIM];
    return e;
}

static void phase(Context *c, unsigned at) {
    KiEffectsState expected = c->before;
    KiEffect e = child(c->row, true);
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

static bool palette(void *u, unsigned player, uint8_t *out) {
    Context *c = u;
    ++c->pals;
    assert(player == c->row[OWNER] && !c->gates && !c->modes && !c->chains);
    phase(c, 1);
    *out = 0xa5;
    return true;
}

static bool gate(void *u, uint8_t *out) {
    Context *c = u;
    ++c->gates;
    assert(c->pals == 1 && !c->modes && !c->chains);
    phase(c, 2);
    *out = (uint8_t)c->row[DC21];
    return true;
}

static bool mode(void *u, uint8_t *out) {
    Context *c = u;
    ++c->modes;
    assert(c->pals == 1 && !c->chains);
    phase(c, 3);
    *out = (uint8_t)c->row[MODE];
    return true;
}

static bool chain(void *u, uint8_t *out) {
    Context *c = u;
    ++c->chains;
    assert(c->modes == 1 && c->row[MODE] == 3);
    phase(c, 3);
    *out = c->chain;
    return true;
}

static bool clear(void *u, uint8_t value) {
    Context *c = u;
    ++c->writes;
    assert(!value && !c->script_reads && !c->pals &&
           !memcmp(&c->before, c->pool, sizeof c->before));
    c->chain = value;
    return true;
}

static bool script(void *u, uint32_t address, uint8_t *out) {
    Context *c = u;
    unsigned offset = address - c->row[CURSOR];
    assert(c->writes == 1 && !c->chain && c->script_reads < 3 && offset == c->script_reads + 2);
    ++c->script_reads;
    if (offset < 4) {
        assert(!memcmp(c->pool, &c->before, sizeof c->before));
    } else {
        phase(c, 4);
    }
    *out = (uint8_t)c->row[offset == 2 ? DEF : offset == 3 ? BONE : OVERRIDE];
    return true;
}

static void init(KiGame *g, const uint32_t *r) {
    unsigned character = ki_character_native(r[KIND]);
    assert(character < KI_CHARACTER_COUNT);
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

static void result(const uint32_t *r, const KiEffectEmitterConstructResult *x) {
    static const KiEffectEmitterConstructStatus status[] = {
        KI_EFFECT_CONSTRUCTED, KI_EFFECT_CONSTRUCT_UNSUPPORTED_DEFINITION,
        KI_EFFECT_CONSTRUCT_UNSUPPORTED_ANATOMY};
    assert(x->status == status[r[STATUS]] && x->source_address == r[PC] &&
           x->read_address == r[ADDRESS] && x->child_allocated && x->child_slot == r[CHILD]);
}

static void run(KiGame *g, const uint8_t *bank, Context *c) {
    const uint32_t *r = c->row;
    KiSimulation before = g->simulation;
    KiEffectEmitterConstructBorrow b = {0x87654321, 0xfedcba98, palette, gate, mode, chain, c};
    if (!r[GATES]) {
        b.read_dc21 = NULL;
    }
    if (!r[CHAINS]) {
        b.read_chain = NULL;
    }
    if (r[WRAP]) {
        KiEffectEmitterOpcode64Borrow w = {&b, clear, c, script, c};
        KiEffectEmitterOpcode64Result x = ki_effects_emitter_opcode64_checked(
            &g->effects, bank, &g->simulation, r[OWNER], r[CURSOR], &w);
        result(r, &x.constructor);
        assert(x.status == (r[STATUS] ? KI_EFFECT_OPCODE64_CONSTRUCTOR_STOPPED
                                      : KI_EFFECT_OPCODE64_COMPLETE) &&
               x.source_address == r[PC] && x.read_address == r[ADDRESS]);
        assert(x.next_script == (r[STATUS] ? 0 : r[CURSOR] + 6u) &&
               x.resume_source_address == (r[STATUS] ? 0 : 0x880067a8u) && c->writes == 1 &&
               c->script_reads == (r[STATUS] ? 2 : 3));
    } else {
        KiEffectEmitterConstructResult x = ki_effects_emitter_construct_checked(
            &g->effects, bank, &g->simulation, r[OWNER], (uint8_t)r[DEF], (uint8_t)r[BONE], &b);
        result(r, &x);
        assert(!c->writes && !c->script_reads);
    }
    KiEffectsState expected = c->before;
    expected.actors[r[CHILD]] = child(r, false);
    assert(!memcmp(&expected, &g->effects, sizeof expected) &&
           !memcmp(&before, &g->simulation, sizeof before));
    assert(c->pals == r[PALS] && c->gates == r[GATES] && c->modes == r[MODES] &&
           c->chains == r[CHAINS] && c->chain == r[FINALCHAIN]);
}

static bool restore_case(unsigned n, const uint32_t *r) {
    return n % 257 == 0 || r[SCRIPT] >= 32 || n == 39 || n == 49 || n == 273 || n == 1518 ||
           n == 1782 || n == 3020;
}

static void codec(const KiGame *a, KiGame *b) {
    uint8_t data[KI_GAME_STATE_CAPACITY], back[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, data, sizeof data);
    assert(n == 94912 && ki_game_load(b, data, n) && ki_game_save(b, back, sizeof back) == n &&
           !memcmp(data, back, n));
}

typedef struct {
    unsigned draws, reads70;
} BirthContext;

static bool birth_draw(void *u, uint32_t *out) {
    BirthContext *c = u;
    static const uint32_t words[] = {0, 0x12345678, 0xffffffff};
    assert(c->draws < 3);
    *out = words[c->draws++];
    return true;
}

static bool retained70(void *u, unsigned owner, uint32_t *out) {
    BirthContext *c = u;
    assert(owner < 2 && c->draws == 3);
    ++c->reads70;
    *out = 0;
    return true;
}

static void birth_limit(const KiGame *g, const uint8_t *bank, const uint32_t *r) {
    KiGame trial, back;
    codec(g, &trial);
    BirthContext c = {0};
    KiEffectEmitterBorrow borrow = {.world_axis_x = 0x200,
                                    .world_axis_z = 0xffffff80,
                                    .read_retained_scale = retained70,
                                    .context = &c};
    KiEffectEmitterBirthResult x = ki_effects_emitter_birth_checked(
        &trial.effects, bank, &trial.simulation, r[CHILD], birth_draw, &c, &borrow);
    assert(x.status == KI_EFFECT_BIRTH_UNSUPPORTED_INITIALIZER && x.source_address == 0x880063bcu &&
           x.read_address == 0x8805e317u + r[SCRIPT] * 8u && x.child_allocated &&
           !x.parent_cleared && c.draws == 3 && c.reads70 == 1);
    codec(&trial, &back); /* Preserves a stopped partial state; no resumed blood tick. */
}

static void invalid_load(KiGame *source, KiGame *target) {
    uint8_t bad[KI_GAME_STATE_CAPACITY], before[KI_GAME_STATE_CAPACITY],
        after[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(source, bad, sizeof bad),
           m = ki_game_save(target, before, sizeof before);
    assert(n == 94912 && m == 94912 && !ki_game_load(target, bad, n) &&
           ki_game_save(target, after, sizeof after) == m && !memcmp(before, after, m));
}

static void raw_codec(const uint8_t *bank, const uint32_t *r) {
    KiGame g, target;
    init(&g, r);
    Context c = context(&g, r);
    run(&g, bank, &c);
    codec(&g, &target);
    KiEffect *e = &g.effects.actors[r[CHILD]];
    assert(e->type == 16);
    static const unsigned ids[] = {0, 31, 32, 127, 128, 255};
    for (unsigned owner = 0; owner < 2; ++owner) {
        for (unsigned i = 0; i < sizeof ids / sizeof ids[0]; ++i) {
            e->type = 16;
            e->victim = owner;
            e->script = ids[i];
            codec(&g, &target);
            assert(target.effects.actors[r[CHILD]].script == ids[i]);
        }
    }
    e->script = 256;
    invalid_load(&g, &target);
    for (unsigned type = 17; type <= 26; ++type) {
        if (type != 18 && type != 19 && type != 22) {
            for (unsigned i = 0; i < 2; ++i) {
                e->type = type;
                e->script = i ? 255 : 32;
                invalid_load(&g, &target);
            }
        }
    }
    e->type = 0;
    e->script = 256;
    codec(&g, &target); /* Existing inactive error-owner policy stays unchanged. */
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && fclose(f) == 0);
    f = fopen(argv[2], "r");
    assert(f);
    uint32_t r[FIELDS], sample[FIELDS] = {0};
    unsigned n = 0, complete = 0, record_stops = 0, anatomy_stops = 0, restores = 0;
    while (fscanf(f, "%u", &r[0]) == 1) {
        for (unsigned i = 1; i < FIELDS; ++i) {
            assert(fscanf(f, "%u", &r[i]) == 1);
        }
        KiGame g, resumed;
        init(&g, r);
        if (restore_case(n, r)) {
            codec(&g, &resumed);
        }
        Context c = context(&g, r);
        run(&g, bank, &c);
        if (restore_case(n, r)) {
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
            if (r[STATUS] && r[SCRIPT] >= 32) {
                Context pc = context(&resumed, r);
                run(&resumed, bank, &pc);
                uint8_t post[KI_GAME_STATE_CAPACITY];
                assert(ki_game_save(&resumed, post, sizeof post) == size && !memcmp(a, post, size));
            }
            ++restores;
        }
        if (r[TYPE] == 16 && r[SCRIPT] >= 32 && !r[FULL]) {
            birth_limit(&g, bank, r);
        }
        if (n == 0) {
            memcpy(sample, r, sizeof sample);
        }
        complete += r[STATUS] == 0;
        record_stops += r[STATUS] == 1;
        anatomy_stops += r[STATUS] == 2;
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 3368 && complete == 2464 &&
           record_stops == 67 && anatomy_stops == 837 && restores == 98);
    raw_codec(bank, sample);
    free(bank);
    printf("effect spans: %u original qualified calls/%ucomplete/%urecord+%uanatomy precise stops, "
           "all byte indices/11identities/32leads, phase+atomicLH and %u standalone "
           "restored/interleaved boundaries PASS; no live blood scheduling\n",
           n, complete, record_stops, anatomy_stops, restores);
    return 0;
}
