/* Original-word birth corpus; no live blood VM/physics or gameplay caller. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SLOT,
    OWNER,
    CHILD,
    MODE,
    COUNT,
    SCRIPT,
    FACING,
    DX,
    DZ,
    SPEED,
    DECAY,
    PALETTE,
    OFFX,
    OFFY,
    VY,
    AXISX,
    AXISZ,
    WORLDX,
    WORLDZ,
    WORLDY,
    SCALE,
    MINIMUM,
    MAXIMUM,
    RANDOM0,
    RANDOM1,
    RANDOM2,
    PARENTTYPE,
    PARENTCOUNT,
    CLEARED,
    INITIALIZER,
    X,
    Z,
    Y,
    VELOCITY,
    GRAVITY,
    OUTDX,
    OUTDZ,
    OUTSPEED,
    OUTDECAY,
    OUTPALETTE,
    GROUP,
    PC,
    FLAGS,
    ATTACK,
    STRETCHX,
    STRETCHY,
    SY,
    FIELDS
};

typedef struct {
    KiEffectsState *pool;
    KiEffectsState before;
    const uint32_t *row;
    unsigned draws, reads70, modes;
    bool fail70, failmode;
} Context;

static int32_t signed32(uint32_t u) {
    int32_t v;
    memcpy(&v, &u, 4);
    return v;
}

static int16_t signed16(uint32_t u) {
    uint16_t h = (uint16_t)u;
    int16_t v;
    memcpy(&v, &h, 2);
    return v;
}

static int8_t signed8(uint32_t u) {
    uint8_t b = (uint8_t)u;
    int8_t v;
    memcpy(&v, &b, 1);
    return v;
}

static bool draw(void *opaque, uint32_t *word) {
    Context *c = opaque;
    assert(c->draws < 3 && !memcmp(c->pool, &c->before, sizeof c->before));
    *word = c->row[RANDOM0 + c->draws++];
    return true;
}

static bool read70(void *opaque, unsigned owner, uint32_t *word) {
    Context *c = opaque;
    const uint32_t *r = c->row;
    KiEffect *p = &c->pool->actors[r[CHILD]];
    ++c->reads70;
    assert(c->draws == 3 && owner == r[OWNER] && p->type == 17 && p->victim == owner);
    assert(p->x == signed32(r[X]) && p->z == signed32(r[Z]) && p->y == signed32(r[Y]));
    assert(!p->rate && !p->pc && !p->group && !p->word_5c && p->stretch_x == 4096 &&
           p->stretch_y == 4096);
    *word = c->fail70 ? 0xdeadbeef : r[SCALE];
    return !c->fail70;
}

static bool mode(void *opaque, uint8_t *byte) {
    Context *c = opaque;
    const uint32_t *r = c->row;
    KiEffect *p = &c->pool->actors[r[CHILD]];
    ++c->modes;
    assert(c->draws == 3 && c->reads70 == 1 && r[SLOT] != r[CHILD]);
    assert(p->group == r[GROUP] && p->pc == r[PC] - 0x8805e310u && p->word_5c == r[SCALE] &&
           !p->sy && p->rate == 0x01000100u);
    assert(p->script == r[INITIALIZER] && !p->timer && !p->frame && p->flags == r[FLAGS]);
    *byte = c->failmode ? 0xed : (uint8_t)r[MODE];
    return !c->failmode;
}

static void initialize(KiGame *g, const uint32_t *r) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    for (unsigned i = 2; i < 32; ++i) {
        g->effects.actors[i].type = 1;
        g->effects.actors[i].decay = 0x5555;
        g->effects.actors[i].word_5c = 0x77777777;
    }
    if (r[CHILD] < 31) {
        memset(&g->effects.actors[r[CHILD]], 0, sizeof(KiEffect));
    }
    KiEffect *e = &g->effects.actors[r[SLOT]];
    memset(e, 0, sizeof *e);
    e->type = 16;
    e->victim = r[OWNER];
    e->count = r[COUNT];
    e->script = r[SCRIPT];
    e->palette = r[PALETTE];
    e->dx = signed16(r[DX]);
    e->dz = signed16(r[DZ]);
    e->speed = signed16(r[SPEED]);
    e->decay = (uint16_t)r[DECAY];
    e->offset_x = signed8(r[OFFX]);
    e->offset_y = (uint8_t)r[OFFY];
    e->vy = signed32(r[VY]);
    e->spread_y = 11;
    e->spread_speed = 19;
    e->angle_min = (uint8_t)r[MINIMUM];
    e->angle_max = (uint8_t)r[MAXIMUM];
    g->effects.active = 23;
    g->effects.peak = 31;
}

static KiEffectEmitterBorrow borrowed(Context *c) {
    const uint32_t *r = c->row;
    KiEffectEmitterBorrow b = {.world_axis_x = r[AXISX],
                               .world_axis_z = r[AXISZ],
                               .read_retained_scale = read70,
                               .read_dc20 = mode,
                               .context = c};
    b.victim[r[OWNER]] =
        (KiEffectEmitterVictimRaw){r[WORLDX], r[WORLDZ], r[WORLDY], signed8(r[FACING])};
    return b;
}

static Context context(KiGame *g, const uint32_t *r) {
    Context c = {.pool = &g->effects, .before = g->effects, .row = r};
    return c;
}

static KiEffect expected_child(const uint32_t *r) {
    KiEffect p;
    memset(&p, 0, sizeof p);
    p.type = 17;
    p.victim = r[OWNER];
    p.x = signed32(r[X]);
    p.z = signed32(r[Z]);
    p.y = signed32(r[Y]);
    p.vy = signed32(r[VELOCITY]);
    p.gravity = signed32(r[GRAVITY]);
    p.dx = signed16(r[OUTDX]);
    p.dz = signed16(r[OUTDZ]);
    p.speed = signed16(r[OUTSPEED]);
    p.decay = (uint16_t)r[OUTDECAY];
    p.palette = r[OUTPALETTE];
    p.group = r[GROUP];
    p.pc = r[PC] - 0x8805e310u;
    p.flags = (uint8_t)r[FLAGS];
    p.attack_class = (uint8_t)r[ATTACK];
    p.stretch_x = (uint16_t)r[STRETCHX];
    p.stretch_y = (uint16_t)r[STRETCHY];
    p.sy = signed32(r[SY]);
    p.script = r[INITIALIZER];
    p.word_5c = r[SCALE];
    p.rate = 0x01000100u;
    return p;
}

static void accepted(KiGame *g, Context *c, const KiEffectEmitterBirthResult *x) {
    const uint32_t *r = c->row;
    assert(x->status == KI_EFFECT_BIRTH_BORN && !x->source_address && !x->read_address &&
           x->child_allocated && x->child_slot == r[CHILD] &&
           x->parent_cleared == (r[CLEARED] != 0));
    assert(x->prefix.status == KI_EFFECT_EMITTER_STOPPED_EMISSION &&
           x->prefix.draws_completed == 3 && c->draws == 3 && c->reads70 == 1 &&
           c->modes == (r[SLOT] != r[CHILD]));
    KiEffectsState expected = c->before;
    if (r[SLOT] != r[CHILD]) {
        if (r[CLEARED]) {
            memset(&expected.actors[r[SLOT]], 0, sizeof(KiEffect));
        } else {
            expected.actors[r[SLOT]].count = r[PARENTCOUNT];
        }
    }
    expected.actors[r[CHILD]] = expected_child(r);
    assert(!memcmp(&expected, &g->effects, sizeof expected));
}

static void codec(const KiGame *a, KiGame *b) {
    uint8_t bytes[KI_GAME_STATE_CAPACITY], back[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, bytes, sizeof bytes);
    assert(n == 94912 && ki_game_load(b, bytes, n));
    assert(ki_game_save(b, back, sizeof back) == n && !memcmp(bytes, back, n));
}

static void failures(const uint8_t *bank, const uint32_t *r) {
    assert(r[SLOT] != r[CHILD]);
    for (unsigned which = 0; which < 4; ++which) {
        KiGame g;
        initialize(&g, r);
        Context c = context(&g, r);
        KiEffectEmitterBorrow b = borrowed(&c);
        c.fail70 = which == 0;
        c.failmode = which == 1;
        if (which == 2) {
            b.read_retained_scale = NULL;
        }
        if (which == 3) {
            b.read_dc20 = NULL;
        }
        KiEffectEmitterBirthResult x = ki_effects_emitter_birth_checked(
            &g.effects, bank, &g.simulation, r[SLOT], draw, &c, &b);
        bool fail70 = which == 0 || which == 2;
        assert(x.status ==
               (fail70 ? KI_EFFECT_BIRTH_MISSING_RETAINED70 : KI_EFFECT_BIRTH_MISSING_DC20));
        assert(x.source_address == (fail70 ? 0x8800438cu : 0x880043bcu) &&
               x.read_address == (fail70 ? 0x8808bc70u + r[OWNER] * 256 : 0x8808dc20u) &&
               x.child_allocated && x.child_slot == r[CHILD] && !x.parent_cleared && c.draws == 3);
        KiEffect *p = &g.effects.actors[r[CHILD]];
        assert(p->type == 17 && p->word_5c == (fail70 ? 0 : r[SCALE]) &&
               p->rate == (fail70 ? 0 : 0x01000100u));
        assert(g.effects.actors[r[SLOT]].count == r[COUNT]);
        assert(!memcmp(&g.effects.actors[r[SLOT]], &c.before.actors[r[SLOT]], sizeof(KiEffect)));
        /* Complete checkpoint + separately restored external draws precede retry. */
        g.effects = c.before;
        c = context(&g, r);
        b = borrowed(&c);
        x = ki_effects_emitter_birth_checked(&g.effects, bank, &g.simulation, r[SLOT], draw, &c,
                                             &b);
        accepted(&g, &c, &x);
    }
    for (unsigned which = 0; which < 4; ++which) {
        KiGame g;
        initialize(&g, r);
        KiEffect *e = &g.effects.actors[r[SLOT]];
        if (which == 0) {
            e->palette = 256;
        } else if (which == 1) {
            e->script = 256;
        } else if (which == 2) {
            e->script = 3;
        } else {
            e->count = 256;
        }
        Context c = context(&g, r);
        KiEffectEmitterBorrow b = borrowed(&c);
        KiEffectEmitterBirthResult x = ki_effects_emitter_birth_checked(
            &g.effects, bank, &g.simulation, r[SLOT], draw, &c, &b);
        assert(x.status == (which == 2 ? KI_EFFECT_BIRTH_UNSUPPORTED_INITIALIZER
                                       : KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE));
        static const uint32_t pcs[] = {0x880042b4u, 0x8800439cu, 0x880063bcu, 0x880043c4u};
        assert(x.source_address == pcs[which] && x.child_allocated && !x.parent_cleared &&
               c.draws == 3 && !g.effects.errors);
        assert(g.effects.actors[r[CHILD]].rate == (which == 3 ? 0x01000100u : 0));
    }
    KiGame g;
    initialize(&g, r);
    g.effects.actors[2].type = 256;
    Context c = context(&g, r);
    KiEffectEmitterBorrow b = borrowed(&c);
    KiEffectEmitterBirthResult x =
        ki_effects_emitter_birth_checked(&g.effects, bank, &g.simulation, r[SLOT], draw, &c, &b);
    assert(x.status == KI_EFFECT_BIRTH_UNREPRESENTABLE_BYTE && x.source_address == 0x88005400u &&
           !x.child_allocated && c.draws == 3 && !memcmp(&g.effects, &c.before, sizeof c.before));
}

static void prefix_routes(const uint8_t *bank, const uint32_t *sample) {
    for (unsigned owner = 0; owner < 2; ++owner) {
        uint32_t r[FIELDS];
        memcpy(r, sample, sizeof r);
        r[OWNER] = owner;
        KiGame g;
        initialize(&g, r);
        KiEffectsState seeded = g.effects;
        assert(ki_game_reset_players(&g, owner ? KI_CHARACTER_COMBO : KI_CHARACTER_SPINAL,
                                     owner ? KI_CHARACTER_SPINAL : KI_CHARACTER_FULGORE, 0));
        g.effects = seeded;
        Context c = context(&g, r);
        KiEffectEmitterBorrow b = borrowed(&c);
        b.read_retained_scale = NULL;
        b.read_dc20 = NULL;
        KiEffectEmitterBirthResult x = ki_effects_emitter_birth_checked(
            &g.effects, bank, &g.simulation, r[SLOT], draw, &c, &b);
        assert(x.status == KI_EFFECT_BIRTH_CANCELLED &&
               x.prefix.status == KI_EFFECT_EMITTER_CANCELLED && !x.child_allocated &&
               x.parent_cleared && c.draws == 3 && !c.reads70 && !c.modes);
        KiEffectsState expected = c.before;
        memset(&expected.actors[r[SLOT]], 0, sizeof(KiEffect));
        assert(!memcmp(&expected, &g.effects, sizeof expected));
    }
    KiGame g;
    initialize(&g, sample);
    Context c = context(&g, sample);
    KiEffectEmitterBorrow b = borrowed(&c);
    KiEffectEmitterBirthResult x = ki_effects_emitter_birth_checked(&g.effects, bank, &g.simulation,
                                                                    sample[SLOT], NULL, NULL, &b);
    assert(x.status == KI_EFFECT_BIRTH_PREFIX_STOPPED &&
           x.prefix.status == KI_EFFECT_EMITTER_MISSING_RANDOM && x.source_address == 0x88005bf0u &&
           !x.child_allocated && !memcmp(&g.effects, &c.before, sizeof c.before));
    x = ki_effects_emitter_birth_checked(&g.effects, bank, &g.simulation, sample[SLOT], draw, &c,
                                         NULL);
    assert(x.status == KI_EFFECT_BIRTH_BAD_CONTEXT &&
           x.prefix.status == KI_EFFECT_EMITTER_BAD_CONTEXT && !x.child_allocated && !c.draws);
    g.effects.actors[sample[SLOT]].victim = 256;
    c = context(&g, sample);
    b = borrowed(&c);
    x = ki_effects_emitter_birth_checked(&g.effects, bank, &g.simulation, sample[SLOT], draw, &c,
                                         &b);
    assert(x.status == KI_EFFECT_BIRTH_PREFIX_STOPPED &&
           x.prefix.status == KI_EFFECT_EMITTER_MISSING_VICTIM && x.source_address == 0x88004274u &&
           !x.child_allocated && c.draws == 3 && !memcmp(&g.effects, &c.before, sizeof c.before));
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
    unsigned n = 0, restores = 0;
    while (fscanf(f, "%u", &r[0]) == 1) {
        for (unsigned i = 1; i < FIELDS; ++i) {
            assert(fscanf(f, "%u", &r[i]) == 1);
        }
        KiGame g, resumed;
        initialize(&g, r);
        if (n % 69 == 0) {
            codec(&g, &resumed);
        }
        Context c = context(&g, r);
        KiEffectEmitterBorrow b = borrowed(&c);
        if (r[SLOT] == r[CHILD]) {
            b.read_dc20 = NULL;
        }
        KiEffectEmitterBirthResult x = ki_effects_emitter_birth_checked(
            &g.effects, bank, &g.simulation, r[SLOT], draw, &c, &b);
        accepted(&g, &c, &x);
        if (n % 69 == 0) {
            KiGame noise;
            uint32_t other[FIELDS];
            memcpy(other, r, sizeof other);
            other[MODE] ^= 3;
            initialize(&noise, other);
            Context nc = context(&noise, other);
            KiEffectEmitterBorrow nb = borrowed(&nc);
            (void)ki_effects_emitter_birth_checked(&noise.effects, bank, &noise.simulation,
                                                   other[SLOT], draw, &nc, &nb);
            Context rc = context(&resumed, r);
            KiEffectEmitterBorrow rb = borrowed(&rc);
            if (r[SLOT] == r[CHILD]) {
                rb.read_dc20 = NULL;
            }
            KiEffectEmitterBirthResult restored = ki_effects_emitter_birth_checked(
                &resumed.effects, bank, &resumed.simulation, r[SLOT], draw, &rc, &rb);
            accepted(&resumed, &rc, &restored);
            uint8_t a[KI_GAME_STATE_CAPACITY], z[KI_GAME_STATE_CAPACITY];
            size_t size = ki_game_save(&g, a, sizeof a);
            assert(ki_game_save(&resumed, z, sizeof z) == size && !memcmp(a, z, size));
            codec(&g, &resumed);
            ++restores;
        }
        if (r[SLOT] == 31 && r[CHILD] == 2 && r[COUNT] == 8 && r[MODE] == 2 && r[SCRIPT] == 19 &&
            r[FACING] == 254) {
            memcpy(sample, r, sizeof sample);
        }
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 690 && sample[SLOT] == 31);
    failures(bank, sample);
    prefix_routes(bank, sample);
    free(bank);
    printf("checked birth: %u original-word cases/all11 initializers/raw32 wraps/ordered aliases, "
           "late poisoned70/mode+width stops, prefix/cancel propagation, %u standalone "
           "codec/interleaved boundaries PASS; no blood tick/GP1 acceptance\n",
           n, restores);
    return 0;
}
