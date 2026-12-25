/* Source-conditioned single blood physical prefix; no VM/default caller/render. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    SLOT,
    VICTIM,
    SCALE,
    FIRST70,
    SECOND70,
    MODE,
    LOCK,
    STRETCH,
    HEIGHT,
    SX,
    VICTIMSX,
    SY,
    X,
    Y,
    Z,
    VY,
    GRAVITY,
    RATE,
    SPEED,
    DECAY,
    IMPULSE,
    DX,
    DZ,
    STAGE,
    FLAG,
    GROUNDOWNER,
    COUNTER,
    REVERSED,
    MISSINGREAD,
    MISSINGWRITE,
    INPUTS
};

enum { STATE_WORDS = 49, CALL_WORDS = 54, MAX_CALLS = 32 };

typedef struct {
    uint32_t in[INPUTS], second_stage, status, pc, address, fail_kind, calls, out[STATE_WORDS],
        call[MAX_CALLS][CALL_WORDS];
} Case;

typedef struct {
    KiEffectsState *pool;
    KiEffectsState before;
    const Case *row;
    unsigned calls;
    uint32_t scratch[2];
} Context;

static int32_t signed32(uint32_t u) {
    int32_t s;
    memcpy(&s, &u, 4);
    return s;
}

static int16_t signed16(uint32_t u) {
    uint16_t h = (uint16_t)u;
    int16_t s;
    memcpy(&s, &h, 2);
    return s;
}

static int signed8(uint32_t u) {
    uint8_t h = (uint8_t)u;
    int8_t s;
    memcpy(&s, &h, 1);
    return s;
}

static KiEffectsState projected(const Context *c, const uint32_t *s) {
    KiEffectsState expected = c->before;
    KiEffect *e = &expected.actors[c->row->in[SLOT]];
    if (!s[0]) {
        memset(e, 0, sizeof(*e));
    }
    e->type = s[0];
    e->x = signed32(s[1]);
    e->z = signed32(s[2]);
    e->y = signed32(s[3]);
    e->vy = signed32(s[4]);
    e->facing = signed8(s[5]);
    e->stretch_x = (uint16_t)s[6];
    e->stretch_y = (uint16_t)(s[6] >> 16);
    e->impulse = signed16(s[7]);
    e->speed = signed16(s[8]);
    e->decay = (uint16_t)s[9];
    e->shadow_height = signed32(s[10]);
    e->sx = signed32(s[11]);
    e->sy = signed32(s[12]);
    e->scale = signed32(s[13]);
    e->gravity = signed32(s[14]);
    for (unsigned i = 0; i < 32; ++i) {
        expected.order[i] = (uint8_t)s[15 + i];
    }
    return expected;
}

static bool callback(Context *c, unsigned role, unsigned arg, uint32_t *value) {
    assert(c->calls < c->row->calls);
    const uint32_t *event = c->row->call[c->calls++];
    assert(event[0] == role && event[1] == arg);
    KiEffectsState expected = projected(c, event + 5);
    if (memcmp(c->pool, &expected, sizeof expected)) {
        fprintf(stderr, "callback state mismatch role%u at%08x\n", role, event[3]);
        assert(0);
    }
    assert(c->scratch[0] == event[52] && c->scratch[1] == event[53]);
    bool fail = c->row->fail_kind == 1 && c->calls == c->row->calls;
    if (role >= 9) {
        assert(*value == event[2]);
        if (!fail) {
            c->scratch[role - 9] = *value;
        }
    } else {
        *value = fail ? 0xdeadbeefu : event[2];
    }
    return !fail;
}

static bool fighter70(void *u, unsigned p, uint32_t *v) {
    return callback(u, 0, p, v);
}

static bool dc20(void *u, uint8_t *v) {
    uint32_t word;
    bool ok = callback(u, 1, 0, &word);
    *v = (uint8_t)word;
    return ok;
}

static bool victim68(void *u, unsigned p, uint32_t *v) {
    return callback(u, 2, p, v);
}

static bool rate40(void *u, unsigned p, uint16_t *v) {
    uint32_t word;
    bool ok = callback(u, 3, p, &word);
    *v = (uint16_t)word;
    return ok;
}

static bool lock9f10(void *u, uint8_t *v) {
    uint32_t word;
    bool ok = callback(u, 4, 0, &word);
    *v = (uint8_t)word;
    return ok;
}

static bool stage6238(void *u, uint8_t *v) {
    uint32_t word;
    bool ok = callback(u, 5, 0, &word);
    *v = (uint8_t)word;
    return ok;
}

static bool groundflag(void *u, uint8_t *v) {
    uint32_t word;
    bool ok = callback(u, 6, 0, &word);
    *v = (uint8_t)word;
    return ok;
}

static bool groundowner(void *u, uint8_t *v) {
    uint32_t word;
    bool ok = callback(u, 7, 0, &word);
    *v = (uint8_t)word;
    return ok;
}

static bool groundcounter(void *u, uint16_t *v) {
    uint32_t word;
    bool ok = callback(u, 8, 0, &word);
    *v = (uint16_t)word;
    return ok;
}

static bool deltax(void *u, uint32_t v) {
    return callback(u, 9, 0, &v);
}

static bool deltaz(void *u, uint32_t v) {
    return callback(u, 10, 0, &v);
}

static Context context(KiGame *g, const Case *r) {
    Context c = {
        .pool = &g->effects, .before = g->effects, .row = r, .scratch = {0x11223344u, 0x55667788u}};
    return c;
}

static KiEffectBloodPhaseBorrow borrowed(Context *c) {
    KiEffectBloodPhaseBorrow b = {fighter70,     dc20,      victim68,   rate40,
                                  lock9f10,      stage6238, groundflag, groundowner,
                                  groundcounter, deltax,    deltaz,     c};
    if (c->row->fail_kind == 2) {
        assert(c->row->calls);
        switch (c->row->call[c->row->calls - 1][0]) {
        case 0:
            b.read_fighter_scale = NULL;
            break;
        case 1:
            b.read_dc20 = NULL;
            break;
        case 2:
            b.read_victim_x = NULL;
            break;
        case 3:
            b.read_actor_rate_low = NULL;
            break;
        case 4:
            b.read_finishing_type = NULL;
            break;
        case 5:
            b.read_stage = NULL;
            break;
        case 6:
            b.read_boss_death_kind = NULL;
            break;
        case 7:
            b.read_boss_death_player = NULL;
            break;
        case 8:
            b.read_boss_death_ticks = NULL;
            break;
        case 9:
            b.write_delta_x = NULL;
            break;
        case 10:
            b.write_delta_z = NULL;
            break;
        default:
            assert(0);
        }
    }
    return b;
}

static void initialize(KiGame *g, const Case *r) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    for (unsigned i = 0; i < 32; ++i) {
        KiEffect *e = &g->effects.actors[i];
        memset(e, 0, sizeof(*e));
        e->type = 1;
        e->word_5c = 0x77770000u + i;
        e->decay = (uint16_t)(0x5555u + i);
    }
    for (unsigned i = 0; i < 32; ++i) {
        g->effects.order[i] = (uint8_t)(r->in[REVERSED] ? 31 - i : i);
    }
    KiEffect *e = &g->effects.actors[r->in[SLOT]];
    memset(e, 0, sizeof(*e));
    e->type = 17;
    e->victim = r->in[VICTIM];
    e->scale = signed32(r->in[SCALE]);
    e->stretch_x = (uint16_t)r->in[STRETCH];
    e->stretch_y = (uint16_t)(r->in[STRETCH] >> 16);
    e->shadow_height = signed32(r->in[HEIGHT]);
    e->sx = signed32(r->in[SX]);
    e->sy = signed32(r->in[SY]);
    e->x = signed32(r->in[X]);
    e->y = signed32(r->in[Y]);
    e->z = signed32(r->in[Z]);
    e->vy = signed32(r->in[VY]);
    e->gravity = signed32(r->in[GRAVITY]);
    e->speed = signed16(r->in[SPEED]);
    e->decay = (uint16_t)r->in[DECAY];
    e->impulse = signed16(r->in[IMPULSE]);
    e->dx = signed16(r->in[DX]);
    e->dz = signed16(r->in[DZ]);
    e->facing = 0x55;
    e->word_5c = 0xfeed1234u;
    e->script = 19;
    e->pc = 0x100;
    e->timer = 17;
    e->frame = 2;
    e->group = 1;
    e->kind = 37;
    e->palette = 42;
    e->flags = 0x5a;
    e->attack_class = 7;
    e->count = 99;
    g->effects.active = 23;
    g->effects.peak = 31;
    g->effects.errors = 13;
    g->effects.rng = 0x1234abcd;
    g->effects.random_clock = 0x6789abcd;
}

static KiEffectBloodPhaseResult execute(KiGame *g, const Case *r, Context *c) {
    *c = context(g, r);
    KiEffectBloodPhaseBorrow b = borrowed(c);
    return ki_effects_blood_phase_checked(&g->effects, r->in[SLOT], &b);
}

static void accepted(KiGame *g, const Case *r, const Context *c, KiEffectBloodPhaseResult x) {
    assert((unsigned)x.status == r->status && x.source_address == r->pc &&
           x.access_address == r->address);
    assert(c->calls == r->calls - (r->fail_kind == 2));
    KiEffectsState expected = projected(c, r->out);
    if (memcmp(&expected, &g->effects, sizeof expected)) {
        fprintf(stderr, "result mismatch status%u source%08x\n", r->status, r->pc);
        assert(0);
    }
    assert(c->scratch[0] == r->out[47] && c->scratch[1] == r->out[48]);
}

static void codec(const KiGame *a, KiGame *b) {
    uint8_t bytes[KI_GAME_STATE_CAPACITY], back[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, bytes, sizeof bytes);
    assert(n == 94912 && ki_game_load(b, bytes, n));
    assert(ki_game_save(b, back, sizeof back) == n && !memcmp(bytes, back, n));
}

static void invalid_codec(const KiGame *a) {
    KiGame kept;
    assert(ki_game_reset_players(&kept, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    KiGame before = kept;
    uint8_t bytes[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, bytes, sizeof bytes);
    assert(n == 94912 && !ki_game_load(&kept, bytes, n) && !memcmp(&kept, &before, sizeof kept));
}

static bool simple70(void *u, unsigned p, uint32_t *v) {
    unsigned *c = u;
    assert(p < 2);
    ++*c;
    *v = 4096;
    return true;
}

static bool simplemode(void *u, uint8_t *v) {
    unsigned *c = u;
    ++*c;
    *v = 0;
    return true;
}

static void admission(const Case *r) {
    KiGame g;
    initialize(&g, r);
    KiEffectsState before = g.effects;
    unsigned calls = 0;
    KiEffectBloodPhaseBorrow b = {
        .read_fighter_scale = simple70, .read_dc20 = simplemode, .context = &calls};
    assert(ki_effects_blood_phase_checked(NULL, 2, &b).status == KI_EFFECT_BLOOD_BAD_CONTEXT);
    assert(ki_effects_blood_phase_checked(&g.effects, 2, NULL).status ==
           KI_EFFECT_BLOOD_BAD_CONTEXT);
    for (unsigned slot = 0; slot < 2; ++slot) {
        assert(ki_effects_blood_phase_checked(&g.effects, slot, &b).status ==
               KI_EFFECT_BLOOD_BAD_CONTEXT);
    }
    assert(ki_effects_blood_phase_checked(&g.effects, 32, &b).status ==
           KI_EFFECT_BLOOD_BAD_CONTEXT);
    g.effects.actors[r->in[SLOT]].type = 16;
    assert(ki_effects_blood_phase_checked(&g.effects, r->in[SLOT], &b).status ==
           KI_EFFECT_BLOOD_BAD_CONTEXT);
    g.effects = before;
    assert(!calls && !memcmp(&g.effects, &before, sizeof before));
    g.effects.actors[r->in[SLOT]].scale = 4352;
    g.effects.order[1] = g.effects.order[0];
    before = g.effects;
    KiEffectBloodPhaseResult x = ki_effects_blood_phase_checked(&g.effects, r->in[SLOT], &b);
    assert(x.status == KI_EFFECT_BLOOD_UNSUPPORTED_ORDER && x.source_address == 0x88006314u &&
           calls == 2 && !memcmp(&g.effects, &before, sizeof before));
    g.effects.actors[r->in[SLOT]].scale = 0;
    g.effects.actors[r->in[SLOT]].victim = 0xdeadbeef;
    calls = 0;
    x = ki_effects_blood_phase_checked(&g.effects, r->in[SLOT], &b);
    assert(x.status == KI_EFFECT_BLOOD_DELETED && calls == 1);
}

static bool read_case(FILE *f, Case *r) {
    if (fscanf(f, "%u", &r->in[0]) != 1) {
        return false;
    }
    for (unsigned i = 1; i < INPUTS; ++i) {
        assert(fscanf(f, "%u", &r->in[i]) == 1);
    }
    assert(fscanf(f, "%u%u%u%u%u%u", &r->second_stage, &r->status, &r->pc, &r->address,
                  &r->fail_kind, &r->calls) == 6 &&
           r->calls <= MAX_CALLS);
    for (unsigned i = 0; i < STATE_WORDS; ++i) {
        assert(fscanf(f, "%u", &r->out[i]) == 1);
    }
    for (unsigned j = 0; j < r->calls; ++j) {
        for (unsigned i = 0; i < CALL_WORDS; ++i) {
            assert(fscanf(f, "%u", &r->call[j][i]) == 1);
        }
    }
    return true;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *f = fopen(argv[1], "r");
    assert(f);
    Case r, sample;
    unsigned n = 0, restores = 0, rejections = 0;
    while (read_case(f, &r)) {
        if (n == 0) {
            sample = r;
        }
        KiGame g, resumed;
        initialize(&g, &r);
        bool roundtrip = r.in[VICTIM] < 2 && (n % 67 == 0 || (n >= 615 && n < 663));
        if (roundtrip) {
            codec(&g, &resumed);
        } else if (r.in[VICTIM] >= 2) {
            invalid_codec(&g);
            ++rejections;
        }
        Context c;
        KiEffectBloodPhaseResult x = execute(&g, &r, &c);
        accepted(&g, &r, &c, x);
        if (roundtrip) {
            KiGame noise;
            initialize(&noise, &sample);
            Context nc;
            KiEffectBloodPhaseResult nx = execute(&noise, &sample, &nc);
            accepted(&noise, &sample, &nc, nx);
            Context rc;
            KiEffectBloodPhaseResult rx = execute(&resumed, &r, &rc);
            accepted(&resumed, &r, &rc, rx);
            assert(!memcmp(&x, &rx, sizeof x) && !memcmp(c.scratch, rc.scratch, sizeof c.scratch));
            uint8_t a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
            size_t size = ki_game_save(&g, a, sizeof a);
            assert(ki_game_save(&resumed, b, sizeof b) == size && !memcmp(a, b, size));
            codec(&g, &resumed);
            ++restores;
        } else if (g.effects.actors[r.in[SLOT]].victim < 2) {
            codec(&g, &resumed);
        } else {
            invalid_codec(&g);
            ++rejections;
        }
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 1011);
    admission(&sample);
    printf("checked blood: %u original-word prefixes/callback partial states, poisoned/null reads "
           "and scratch writers, raw widths/floors/deletions, %u standalone restored/interleaved "
           "codec boundaries/%u preserved wide-victim loader rejections PASS; no "
           "VM/default/render/pool caller acceptance\n",
           n, restores, rejections);
    return 0;
}
