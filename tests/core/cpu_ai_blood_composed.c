/* Internal04574 fixture + public physical/VM/tail composition; no default tick. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/effects/effects.c"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

enum {
    KIND,
    SLOT,
    VICTIM,
    RATEWORD,
    LOCK9F12,
    FAILKIND,
    CALLS,
    OUTER,
    PHASESTATUS,
    PHASEPC,
    PHASEACCESS,
    VMSTATUS,
    VMSTOP,
    VMPC,
    VMACCESS,
    VMLOCAL,
    VMSTORED,
    MODE,
    LOCK9F10,
    STAGE,
    GROUNDFLAG,
    GROUNDOWNER,
    COUNTER,
    FIRST70,
    SECOND70,
    VICTIMSX,
    VIRTUALWRAP,
    HEADER_WORDS
};

enum { STATE_WORDS = 52, CALL_WORDS = 57 };

typedef struct {
    uint32_t h[HEADER_WORDS], initial[STATE_WORDS], out[STATE_WORDS];
    uint32_t (*call)[CALL_WORDS];
} Case;

typedef struct {
    KiGame *game;
    KiGame before;
    const Case *row;
    const uint8_t *bank;
    unsigned calls;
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
    uint8_t b = (uint8_t)u;
    int8_t s;
    memcpy(&s, &b, 1);
    return s;
}

static void project_actor(KiEffect *e, const uint32_t *s) {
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
    e->pc = s[0] ? s[15] - 0x8805e310u : 0;
    e->timer = signed32(s[16]);
    e->frame = s[17];
}

static KiEffectsState projected(const Context *c, const uint32_t *s) {
    KiEffectsState expected = c->before.effects;
    project_actor(&expected.actors[c->row->h[SLOT]], s);
    for (unsigned i = 0; i < 32; ++i) {
        expected.order[i] = (uint8_t)s[18 + i];
    }
    return expected;
}

static bool observe(Context *c, unsigned role, unsigned arg, uint32_t *value, bool available) {
    assert(c->calls < c->row->h[CALLS]);
    const uint32_t *event = c->row->call[c->calls++];
    assert(event[0] == role && event[1] == arg);
    KiEffectsState expected = projected(c, event + 5);
    if (memcmp(&expected, &c->game->effects, sizeof expected)) {
        fprintf(stderr, "callback partial state role%u at%08x\n", role, event[3]);
        assert(0);
    }
    assert(c->game->delta_x == event[55] && c->game->delta_z == event[56]);
    bool failed = !available || (c->row->h[FAILKIND] == 1 && c->calls == c->row->h[CALLS]);
    if (available) {
        assert(*value == event[2]);
    }
    if (role >= 9 && role <= 10) {
        if (!failed) {
            if (role == 9) {
                c->game->delta_x = *value;
            } else {
                c->game->delta_z = *value;
            }
        }
    } else if (failed) {
        *value = 0xdeadbeefu;
    }
    return !failed;
}

static bool read70(void *u, unsigned p, uint32_t *v) {
    Context *c = u;
    assert(p < 2);
    *v = c->row->h[p ? SECOND70 : FIRST70];
    return observe(c, 0, p, v, true);
}

static bool dc20(void *u, uint8_t *v) {
    Context *c = u;
    uint32_t w = c->row->h[MODE];
    bool ok = observe(c, 1, 0, &w, true);
    *v = (uint8_t)w;
    return ok;
}

static bool victim68(void *u, unsigned p, uint32_t *v) {
    Context *c = u;
    assert(p == c->row->h[VICTIM] && p < 2);
    *v = c->row->h[VICTIMSX];
    return observe(c, 2, p, v, true);
}

static bool rate40(void *u, unsigned p, uint16_t *v) {
    Context *c = u;
    assert(p == c->row->h[SLOT]);
    uint32_t w = (uint16_t)c->game->effects.actors[p].rate;
    bool ok = observe(c, 3, p, &w, true);
    *v = (uint16_t)w;
    return ok;
}

static bool lock9f10(void *u, uint8_t *v) {
    Context *c = u;
    uint32_t w = c->row->h[LOCK9F10];
    bool ok = observe(c, 4, 0, &w, true);
    *v = (uint8_t)w;
    return ok;
}

static bool stage6238(void *u, uint8_t *v) {
    Context *c = u;
    uint32_t w = c->row->h[STAGE];
    bool ok = observe(c, 5, 0, &w, true);
    *v = (uint8_t)w;
    return ok;
}

static bool groundflag(void *u, uint8_t *v) {
    Context *c = u;
    uint32_t w = c->row->h[GROUNDFLAG];
    bool ok = observe(c, 6, 0, &w, true);
    *v = (uint8_t)w;
    return ok;
}

static bool groundowner(void *u, uint8_t *v) {
    Context *c = u;
    uint32_t w = c->row->h[GROUNDOWNER];
    bool ok = observe(c, 7, 0, &w, true);
    *v = (uint8_t)w;
    return ok;
}

static bool groundcounter(void *u, uint16_t *v) {
    Context *c = u;
    uint32_t w = c->row->h[COUNTER];
    bool ok = observe(c, 8, 0, &w, true);
    *v = (uint16_t)w;
    return ok;
}

static bool deltax(void *u, uint32_t v) {
    return observe(u, 9, 0, &v, true);
}

static bool deltaz(void *u, uint32_t v) {
    return observe(u, 10, 0, &v, true);
}

static bool program(void *u, uint32_t address, uint8_t *v) {
    Context *c = u;
    bool normal = address >= 0x8805e310u && address < 0x8805e900u,
         wrap = c->row->h[VIRTUALWRAP] && address >= 0xfffffffeu;
    bool available = normal || wrap;
    uint32_t w = normal ? c->bank[KI_FX_SCRIPTS + address - 0x8805e310u]
                 : wrap ? c->bank[KI_FX_SCRIPTS + 0x206u + (address - 0xfffffffeu)]
                        : 0;
    bool ok = observe(c, 11, address, &w, available);
    *v = (uint8_t)w;
    return ok;
}

static bool rate42(void *u, unsigned p, uint16_t *v) {
    Context *c = u;
    assert(p == c->row->h[SLOT]);
    uint32_t w = c->game->effects.actors[p].rate >> 16;
    bool ok = observe(c, 12, p, &w, true);
    *v = (uint16_t)w;
    return ok;
}

static bool lock9f12(void *u, uint16_t *v) {
    Context *c = u;
    uint32_t w = c->game->cpu_ai_state.reserved[10] | (uint32_t)c->game->cpu_ai_state.reserved[11]
                                                          << 8;
    bool ok = observe(c, 13, 0, &w, true);
    *v = (uint16_t)w;
    return ok;
}

static Context context(KiGame *g, const Case *r, const uint8_t *bank) {
    Context c = {.game = g, .before = *g, .row = r, .bank = bank};
    return c;
}

static KiEffectBloodPhaseBorrow physical_borrow(Context *c) {
    KiEffectBloodPhaseBorrow b = {read70,        dc20,      victim68,   rate40,
                                  lock9f10,      stage6238, groundflag, groundowner,
                                  groundcounter, deltax,    deltaz,     c};
    return b;
}

static KiEffectBloodVmBorrow vm_borrow(Context *c) {
    KiEffectBloodVmBorrow b = {program, rate42, lock9f12, c};
    if (c->row->h[FAILKIND] == 2) {
        unsigned role = c->row->call[c->row->h[CALLS] - 1][0];
        if (role == 11) {
            b.read_program_byte = NULL;
        } else if (role == 12) {
            b.read_actor_rate_high = NULL;
        } else {
            assert(role == 13);
            b.read_ultra_mode = NULL;
        }
    }
    return b;
}

static void initialize(KiGame *g, const Case *r) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    g->cpu_ai_state.reserved[10] = (uint8_t)r->h[LOCK9F12];
    g->cpu_ai_state.reserved[11] = (uint8_t)(r->h[LOCK9F12] >> 8);
    for (unsigned i = 0; i < 32; ++i) {
        KiEffect *e = &g->effects.actors[i];
        memset(e, 0, sizeof(*e));
        e->type = 1;
        e->word_5c = 0x77770000u + i;
        e->decay = (uint16_t)(0x5555u + i);
    }
    KiEffect *e = &g->effects.actors[r->h[SLOT]];
    memset(e, 0, sizeof(*e));
    e->victim = r->h[VICTIM];
    e->dx = 256;
    e->dz = 0;
    e->word_5c = 0xfeed1234u;
    e->script = 19;
    e->group = 1;
    e->kind = 37;
    e->palette = 42;
    e->flags = 0x5a;
    e->attack_class = 7;
    e->count = 99;
    project_actor(e, r->initial);
    e->rate = r->h[RATEWORD];
    g->delta_x = 0x11223344u;
    g->delta_z = 0x55667788u;
    for (unsigned i = 0; i < 32; ++i) {
        g->effects.order[i] = (uint8_t)r->initial[18 + i];
    }
    g->effects.active = 23;
    g->effects.peak = 31;
    g->effects.errors = 13;
    g->effects.rng = 0x1234abcd;
    g->effects.random_clock = 0x6789abcd;
}

static KiEffectBloodResult execute(KiGame *g, const Case *r, Context *c, const uint8_t *bank) {
    *c = context(g, r, bank);
    KiEffectBloodPhaseBorrow p = physical_borrow(c);
    KiEffectBloodVmBorrow v = vm_borrow(c);
    const KiEffectBloodVmBorrow *vp = r->h[FAILKIND] == 3 ? NULL : &v;
    if (r->h[KIND]) {
        return ki_effects_blood_checked(&g->effects, r->h[SLOT], &p, vp);
    }
    KiEffectBloodResult x = {0};
    x.vm = blood_vm_tail_checked(&g->effects, r->h[SLOT], vp);
    x.status = x.vm.status == KI_EFFECT_BLOOD_VM_TERMINAL   ? KI_EFFECT_BLOOD_CALL_DELETED
               : x.vm.status == KI_EFFECT_BLOOD_VM_RETURNED ? KI_EFFECT_BLOOD_CALL_RETURNED
                                                            : KI_EFFECT_BLOOD_CALL_VM_STOPPED;
    return x;
}

static void accepted(KiGame *g, const Case *r, const Context *c, const KiEffectBloodResult *x) {
    assert((unsigned)x->status == r->h[OUTER]);
    if (r->h[KIND]) {
        assert((unsigned)x->physical.status == r->h[PHASESTATUS] &&
               x->physical.source_address == r->h[PHASEPC] &&
               x->physical.access_address == r->h[PHASEACCESS]);
    }
    assert((unsigned)x->vm.status == r->h[VMSTATUS] && (unsigned)x->vm.stop == r->h[VMSTOP] &&
           x->vm.source_address == r->h[VMPC] && x->vm.access_address == r->h[VMACCESS] &&
           x->vm.local_a1 == r->h[VMLOCAL] && x->vm.stored20 == r->h[VMSTORED]);
    assert(c->calls == r->h[CALLS] - (r->h[FAILKIND] == 2));
    KiGame expected = c->before;
    expected.effects = projected(c, r->out);
    expected.delta_x = r->out[50];
    expected.delta_z = r->out[51];
    assert(!memcmp(&expected, g, sizeof expected) && c->game->delta_x == r->out[50] &&
           c->game->delta_z == r->out[51] &&
           g->effects.actors[r->h[SLOT]].rate == (r->out[0] ? r->h[RATEWORD] : 0));
}

static void codec(const KiGame *a, KiGame *b) {
    uint8_t bytes[KI_GAME_STATE_CAPACITY], back[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, bytes, sizeof bytes);
    assert(n == 94912 && ki_game_load(b, bytes, n));
    assert(ki_game_save(b, back, sizeof back) == n && !memcmp(bytes, back, n));
}

static bool read_case(FILE *f, Case *r) {
    if (fscanf(f, "%u", &r->h[0]) != 1) {
        return false;
    }
    for (unsigned i = 1; i < HEADER_WORDS; ++i) {
        assert(fscanf(f, "%u", &r->h[i]) == 1);
    }
    assert(r->h[CALLS] < 768);
    for (unsigned i = 0; i < STATE_WORDS; ++i) {
        assert(fscanf(f, "%u", &r->initial[i]) == 1);
    }
    for (unsigned i = 0; i < STATE_WORDS; ++i) {
        assert(fscanf(f, "%u", &r->out[i]) == 1);
    }
    r->call = calloc(r->h[CALLS] ? r->h[CALLS] : 1, sizeof(*r->call));
    assert(r->call);
    for (unsigned j = 0; j < r->h[CALLS]; ++j) {
        for (unsigned i = 0; i < CALL_WORDS; ++i) {
            assert(fscanf(f, "%u", &r->call[j][i]) == 1);
        }
    }
    return true;
}

static Case clone(const Case *r) {
    Case x = *r;
    x.call = malloc((r->h[CALLS] ? r->h[CALLS] : 1) * sizeof(*r->call));
    assert(x.call);
    memcpy(x.call, r->call, r->h[CALLS] * sizeof(*r->call));
    return x;
}

static bool byte_provider(void *u, uint32_t address, uint8_t *v) {
    const uint8_t *bytes = u;
    if (address < 0x88050000u || address >= 0x88050004u) {
        return false;
    }
    *v = bytes[address - 0x88050000u];
    return true;
}

static void admission(const Case *sample, const uint8_t *bank) {
    KiGame g;
    initialize(&g, sample);
    KiEffectsState before = g.effects;
    KiEffectBloodResult x = ki_effects_blood_checked(NULL, 2, NULL, NULL);
    assert(x.status == KI_EFFECT_BLOOD_CALL_PHASE_STOPPED &&
           x.vm.status == KI_EFFECT_BLOOD_VM_UNRUN);
    x = ki_effects_blood_checked(&g.effects, 32, NULL, NULL);
    assert(x.physical.status == KI_EFFECT_BLOOD_BAD_CONTEXT &&
           x.vm.status == KI_EFFECT_BLOOD_VM_UNRUN && !memcmp(&g.effects, &before, sizeof before));
    /* Explicit unsupported source position/order: native admission probes, not
     * original immutable program reachability. No clamp/native error clear. */
    static const uint8_t badpos[] = {0, 16, 255, 99};
    KiEffectBloodVmBorrow v = {.read_program_byte = byte_provider, .context = (void *)badpos};
    KiEffect *e = &g.effects.actors[sample->h[SLOT]];
    e->pc = 0x88050000u - 0x8805e310u;
    e->timer = 0;
    before = g.effects;
    KiEffectBloodVmResult r = blood_vm_tail_checked(&g.effects, sample->h[SLOT], &v);
    assert(r.status == KI_EFFECT_BLOOD_VM_STOPPED &&
           r.stop == KI_EFFECT_BLOOD_VM_UNSUPPORTED_ORDER && r.source_address == 0x88006cacu &&
           !memcmp(&g.effects, &before, sizeof before));
    static const uint8_t sort[] = {0, 16, 1, 99};
    v.context = (void *)sort;
    g.effects.order[1] = g.effects.order[0];
    before = g.effects;
    r = blood_vm_tail_checked(&g.effects, sample->h[SLOT], &v);
    assert(r.stop == KI_EFFECT_BLOOD_VM_UNSUPPORTED_ORDER && r.source_address == 0x88006314u &&
           !memcmp(&g.effects, &before, sizeof before));
    static const uint8_t nosort[] = {0, 16, 0, 99};
    v.context = (void *)nosort;
    r = blood_vm_tail_checked(&g.effects, sample->h[SLOT], &v);
    assert(r.stop == KI_EFFECT_BLOOD_VM_MISSING_READ && r.source_address == 0x880067a8u &&
           r.access_address == 0x88050004u && r.local_a1 == 0x88050004u &&
           r.stored20 == 0x88050000u && !memcmp(&g.effects, &before, sizeof before));
    (void)bank;
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && fclose(f) == 0);
    f = fopen(argv[2], "r");
    assert(f);
    Case r, noise;
    unsigned n = 0, restores = 0;
    while (read_case(f, &r)) {
        if (!n) {
            noise = clone(&r);
        }
        KiGame g, resumed;
        initialize(&g, &r);
        bool restore = r.h[VICTIM] < 2 && (n % 11 == 0 || r.h[FAILKIND] || r.h[VIRTUALWRAP] ||
                                           r.h[VMSTOP] == KI_EFFECT_BLOOD_VM_UNSUPPORTED_RATE ||
                                           r.h[VMSTOP] == KI_EFFECT_BLOOD_VM_SAFETY_LIMIT);
        if (restore) {
            codec(&g, &resumed);
        }
        Context c;
        KiEffectBloodResult x = execute(&g, &r, &c, bank);
        accepted(&g, &r, &c, &x);
        if (restore) {
            KiGame other;
            initialize(&other, &noise);
            Context nc;
            KiEffectBloodResult nx = execute(&other, &noise, &nc, bank);
            accepted(&other, &noise, &nc, &nx);
            Context rc;
            KiEffectBloodResult rx = execute(&resumed, &r, &rc, bank);
            accepted(&resumed, &r, &rc, &rx);
            assert(!memcmp(&x, &rx, sizeof x) && g.delta_x == resumed.delta_x &&
                   g.delta_z == resumed.delta_z);
            uint8_t a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
            size_t size = ki_game_save(&g, a, sizeof a);
            assert(ki_game_save(&resumed, b, sizeof b) == size && !memcmp(a, b, size));
            codec(&g, &resumed);
            ++restores;
        } else {
            codec(&g, &resumed);
        }
        free(r.call);
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 140);
    admission(&noise, bank);
    free(noise.call);
    free(bank);
    printf("checked blood composed: %u original-word boundary/composed cases, exact "
           "callback/physical/frame/tail stores, typed program/rate42/raw9F12 and late "
           "poison/NULL/safety stops, %u standalone codec/restored/interleaved boundaries PASS; no "
           "default/render/projection/wholeVM acceptance\n",
           n, restores);
    return 0;
}
