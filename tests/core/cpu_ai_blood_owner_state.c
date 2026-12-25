/* Canonical rate40/shared deltas; CLI BANK FOUR-ACTUAL-V69-STATES. No default binding. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { OLD_BYTES = 94760, BLOOD_END = 94896, BYTES = 94912, DX_AT = 94888, DZ_AT = 94892 };

static const uint32_t raw[] = {0,          1,          0x01000200, 0x02000100,
                               0x7fffffff, 0x80000000, 0xffff0001, 0xffffffff};

static uint32_t get(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static void digest(uint8_t *p) {
    uint32_t h = 2166136261u;
    for (unsigned i = 16; i < BYTES; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    put(p + 12, h);
}

static void init(KiGame *g) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
}

static void save(const KiGame *g, uint8_t *p) {
    assert(ki_game_save(g, p, BYTES) == BYTES && get(p) == 0x5347494b &&
           get(p + 4) == CHECKPOINT_VERSION && get(p + 8) == BYTES);
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[BYTES], y[BYTES];
    save(a, x);
    save(b, y);
    assert(!memcmp(x, y, sizeof x));
}

static void zero(const KiEffect *e) {
    KiEffect z = {0};
    assert(!memcmp(e, &z, sizeof z));
}

static void reject(KiGame *g, const void *p, size_t n) {
    KiGame before = *g;
    assert(!ki_game_load(g, p, n) && !memcmp(g, &before, sizeof before));
}

static void codec(void) {
    KiGame a, b;
    uint8_t wire[BYTES], copy[BYTES], back[BYTES];
    init(&a);
    assert(ki_game_save(&a, NULL, 0) == BYTES);
    for (unsigned round = 0; round < 8; ++round) {
        for (unsigned i = 0; i < 32; ++i) {
            a.effects.actors[i].rate = raw[(i + round) % 8];
        }
        a.delta_x = raw[round];
        a.delta_z = raw[7 - round];
        KiGame before = a;
        save(&a, wire);
        assert(!memcmp(&a, &before, sizeof a));
        for (unsigned i = 0; i < 32; ++i) {
            assert(get(wire + OLD_BYTES + 4 * i) == a.effects.actors[i].rate);
        }
        assert(get(wire + DX_AT) == a.delta_x && get(wire + DZ_AT) == a.delta_z &&
               ki_game_load(&b, wire, sizeof wire));
        same(&a, &b);
    }
    for (unsigned i = OLD_BYTES; i < BLOOD_END; ++i) {
        memcpy(copy, wire, sizeof copy);
        copy[i] ^= 0x80;
        digest(copy);
        assert(ki_game_load(&b, copy, sizeof copy));
        save(&b, back);
        assert(!memcmp(copy, back, sizeof copy));
    }
    reject(&b, NULL, sizeof wire);
    reject(&b, wire, sizeof wire - 1);
    memcpy(copy, wire, sizeof copy);
    put(copy + 4, 69);
    reject(&b, copy, sizeof copy);
    memcpy(copy, wire, sizeof copy);
    put(copy + 8, BYTES - 4);
    reject(&b, copy, sizeof copy);
    memcpy(copy, wire, sizeof copy);
    copy[12] ^= 1;
    reject(&b, copy, sizeof copy);
    /* Prior base1C reserved half remains checked; no weakening for raw new words. */
    memcpy(copy, wire, sizeof copy);
    put(copy + OLD_BYTES - 4, 0x10000);
    digest(copy);
    reject(&b, copy, sizeof copy);
    memset(copy, 0xa5, sizeof copy);
    assert(!ki_game_save(&a, copy, sizeof copy - 1));
    for (unsigned i = 0; i < sizeof copy; ++i) {
        assert(copy[i] == 0xa5);
    }
}

static unsigned prior(const uint8_t *bank, const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f);
    uint8_t old[OLD_BYTES], wire[BYTES];
    unsigned n = 0;
    while (fread(old, 1, sizeof old, f) == sizeof old) {
        assert(get(old) == 0x5347494b && get(old + 4) == 69 && get(old + 8) == OLD_BYTES);
        uint32_t h = 2166136261u;
        for (unsigned i = 16; i < sizeof old; ++i) {
            h = (h ^ old[i]) * 16777619u;
        }
        assert(h == get(old + 12));
        KiGame a, b, noise;
        init(&a);
        reject(&a, old, sizeof old);
        /* Test-only explicit old-payload preservation adapter; no version69 loader. */
        memcpy(wire, old, sizeof old);
        memset(wire + OLD_BYTES, 0, BYTES - OLD_BYTES);
        put(wire + 4, CHECKPOINT_VERSION);
        put(wire + 8, BYTES);
        digest(wire);
        assert(ki_game_load(&a, wire, sizeof wire));
        uint8_t back[BYTES];
        save(&a, back);
        assert(!memcmp(back, wire, sizeof wire) && !memcmp(back + 16, old + 16, OLD_BYTES - 16));
        for (unsigned i = 0; i < 32; ++i) {
            assert(!a.effects.actors[i].rate);
        }
        assert(!a.delta_x && !a.delta_z);
        assert(ki_game_load(&b, wire, sizeof wire));
        init(&noise);
        for (unsigned tick = 0; tick < 100; ++tick) {
            if (tick == 19 || tick == 63) {
                save(&a, wire);
                assert(ki_game_load(&b, wire, sizeof wire));
            }
            KiTickInput in = {.tick = a.simulation.tick};
            assert(ki_game_step(&a, bank, &in));
            KiTickInput other = {.tick = noise.simulation.tick};
            assert(ki_game_step(&noise, bank, &other));
            assert(ki_game_step(&b, bank, &in));
            same(&a, &b);
        }
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 4);
    return n;
}

static void allocation_delete_errors(const uint8_t *bank) {
    KiGame g;
    init(&g);
    g.delta_x = 0x12345678;
    g.delta_z = 0x9abcdef0;
    for (unsigned full = 0; full < 2; ++full) {
        for (unsigned i = 2; i < 32; ++i) {
            g.effects.actors[i].type = full ? 1 : 0;
            g.effects.actors[i].rate = 0xffffffff;
        }
        unsigned slot = ki_effects_allocate(&g.effects);
        assert(slot == (full ? 31 : 2));
        zero(&g.effects.actors[slot]);
        assert(g.delta_x == 0x12345678 && g.delta_z == 0x9abcdef0);
        KiEffect *e = &g.effects.actors[slot];
        e->type = 31;
        e->timer = 31;
        e->rate = 0x8000ffff;
        ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
        zero(e);
        assert(g.delta_x == 0x12345678 && g.delta_z == 0x9abcdef0);
    }
    init(&g);
    KiEffect *e = &g.effects.actors[2];
    e->type = 21;
    e->pc = KI_FX_BYTES;
    e->rate = 0x8000ffff;
    ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
    assert(!e->type && g.effects.errors == 1 && e->rate == 0x8000ffff);
    uint8_t bytes[BYTES];
    save(&g, bytes);
    KiGame b;
    assert(ki_game_load(&b, bytes, sizeof bytes));
    same(&g, &b);
    /* Existing unchecked blood birth must not acquire a fabricated fixed rate. */
    init(&g);
    e = &g.effects.actors[2];
    e->type = 16;
    e->victim = 0;
    e->script = 1;
    e->count = 2;
    e->vy = 256;
    e->offset_y = 32;
    e->speed = 512;
    ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
    assert(g.effects.actors[3].type == 17 && !g.effects.actors[3].rate);
    init(&g);
    for (unsigned i = 0; i < 32; ++i) {
        g.effects.actors[i].rate = raw[i % 8];
    }
    g.delta_x = 0xffffffff;
    g.delta_z = 0x80000000;
    g.combat.freeze_ticks = 6;
    uint8_t wire[BYTES];
    save(&g, wire);
    assert(ki_game_load(&b, wire, sizeof wire));
    for (unsigned tick = 0; tick < 100; ++tick) {
        KiTickInput in = {.tick = g.simulation.tick};
        assert(ki_game_step(&g, bank, &in) && ki_game_step(&b, bank, &in));
        same(&g, &b);
        for (unsigned i = 0; i < 32; ++i) {
            assert(g.effects.actors[i].rate == raw[i % 8]);
        }
        assert(g.delta_x == 0xffffffff && g.delta_z == 0x80000000);
    }
    assert(!g.combat.freeze_ticks);
}

typedef struct {
    KiGame *g;
    unsigned actor, writes;
    int32_t oldx, oldz;
    bool zero;
} Bound;

static bool mode(void *u, uint8_t *v) {
    (void)u;
    *v = 3;
    return true;
}

static bool raw68(void *u, unsigned p, uint32_t *v) {
    (void)u;
    assert(p < 2);
    *v = 0;
    return true;
}

static bool lowrate(void *u, unsigned p, uint16_t *v) {
    Bound *b = u;
    assert(p == b->actor);
    *v = (uint16_t)b->g->effects.actors[p].rate;
    return true;
}

static bool lock(void *u, uint8_t *v) {
    (void)u;
    *v = 0;
    return true;
}

static bool stage(void *u, uint8_t *v) {
    (void)u;
    *v = 0;
    return true;
}

static bool flag(void *u, uint8_t *v) {
    (void)u;
    *v = 0;
    return true;
}

static bool dx(void *u, uint32_t v) {
    Bound *b = u;
    KiEffect *e = &b->g->effects.actors[b->actor];
    assert(!b->zero && b->writes++ == 0 && !e->impulse && e->x == b->oldx && e->z == b->oldz);
    b->g->delta_x = v;
    return true;
}

static bool dz(void *u, uint32_t v) {
    Bound *b = u;
    KiEffect *e = &b->g->effects.actors[b->actor];
    assert(!b->zero && b->writes++ == 1 && (uint32_t)e->x == (uint32_t)b->oldx + b->g->delta_x &&
           e->z == b->oldz);
    b->g->delta_z = v;
    return true;
}

static void phase(KiGame *g, unsigned slot) {
    KiEffect *e = &g->effects.actors[slot];
    Bound b = {g, slot, 0, e->x, e->z, !e->speed && !e->impulse};
    uint32_t x = g->delta_x, z = g->delta_z;
    KiEffectBloodPhaseBorrow p = {.read_dc20 = mode,
                                  .read_victim_x = raw68,
                                  .read_actor_rate_low = lowrate,
                                  .read_finishing_type = lock,
                                  .read_stage = stage,
                                  .read_boss_death_kind = flag,
                                  .write_delta_x = dx,
                                  .write_delta_z = dz,
                                  .context = &b};
    KiEffectBloodPhaseResult r = ki_effects_blood_phase_checked(&g->effects, slot, &p);
    assert(r.status == KI_EFFECT_BLOOD_STOPPED_VM && r.source_address == 0x88004574u &&
           b.writes == (b.zero ? 0 : 2));
    if (b.zero) {
        assert(g->delta_x == x && g->delta_z == z);
    }
}

static void two_actor_restore(void) {
    KiGame a, b, noise;
    init(&a);
    init(&noise);
    for (unsigned i = 0; i < 2; ++i) {
        unsigned slot = i ? 31 : 2;
        KiEffect *e = &a.effects.actors[slot];
        e->type = 17;
        e->victim = i;
        e->y = 200000;
        e->speed = i ? 0 : 512;
        e->decay = 1;
        e->dx = i ? -256 : 256;
        e->dz = -128;
        e->rate = i ? 0x02000080 : 0x01000100;
        noise.effects.actors[slot] = *e;
    }
    a.delta_x = 0x11223344;
    a.delta_z = 0x55667788;
    noise.delta_x = 0xffffffff;
    uint8_t wire[BYTES];
    save(&a, wire);
    assert(ki_game_load(&b, wire, sizeof wire));
    for (unsigned tick = 0; tick < 100; ++tick) {
        if (tick == 19 || tick == 63) {
            save(&a, wire);
            assert(ki_game_load(&b, wire, sizeof wire));
        }
        phase(&a, 2);
        uint32_t x = a.delta_x, z = a.delta_z;
        phase(&noise, 31);
        phase(&a, 31);
        assert(a.delta_x == x && a.delta_z == z);
        phase(&b, 2);
        phase(&noise, 2);
        phase(&b, 31);
        same(&a, &b);
        assert(a.effects.actors[2].rate == 0x01000100 && a.effects.actors[31].rate == 0x02000080);
    }
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && fclose(f) == 0);
    codec();
    allocation_delete_errors(bank);
    two_actor_restore();
    unsigned n = prior(bank, argv[2]);
    free(bank);
    printf("blood raw40/shared delta owners: all136wirebytes/raw32/transactional rejects, "
           "allocation/delete/error/default isolation, two actual-slot checked physical phases "
           "with shared retention+100restore/interleave, %u actualv69 payloads/400default suffix "
           "ticks +100freeze owner ticks PASS; no default binding/render/fullblood acceptance\n",
           n);
    return 0;
}
