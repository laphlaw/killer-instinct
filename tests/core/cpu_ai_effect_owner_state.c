/* Canonical raw86/5C owners only; no full emitter or victim70 admission.
 * CLI: immutable effect bank, four concatenated actual v67 app checkpoints. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PRIOR_BYTES = 94556, STATE_BYTES = 94912, WORD5C_AT = 94620, OWNER_END = 94748 };

static const uint16_t halves[] = {0, 1, 8, 255, 256, 0x7fff, 0x8000, 0xffff};
static const uint32_t words[] = {0,          1,          0x12345678, 0x7fffffff,
                                 0x80000000, 0xffffffff, 0xabcdef00, 0x01020304};

static uint32_t get(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static void hash(uint8_t *p) {
    uint32_t h = 2166136261u;
    for (unsigned i = 16; i < STATE_BYTES; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    put(p + 12, h);
}

static void init(KiGame *g) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
}

static void save(const KiGame *g, uint8_t *p) {
    assert(ki_game_save(g, p, STATE_BYTES) == STATE_BYTES);
    assert(get(p) == 0x5347494b && get(p + 4) == CHECKPOINT_VERSION && get(p + 8) == STATE_BYTES);
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[STATE_BYTES], y[STATE_BYTES];
    save(a, x);
    save(b, y);
    assert(!memcmp(x, y, sizeof x));
}

static void zero(const KiEffect *e) {
    KiEffect z;
    memset(&z, 0, sizeof z);
    assert(!memcmp(e, &z, sizeof z));
}

static void rejected(KiGame *g, const void *p, size_t n) {
    KiGame before = *g;
    assert(!ki_game_load(g, p, n));
    assert(!memcmp(g, &before, sizeof before));
}

static void codec(void) {
    KiGame a, b;
    uint8_t wire[STATE_BYTES], copy[STATE_BYTES];
    init(&a);
    assert(ki_game_save(&a, NULL, 0) == STATE_BYTES);
    for (unsigned round = 0; round < 8; ++round) {
        for (unsigned i = 0; i < 32; ++i) {
            a.effects.actors[i].decay = halves[(i + round) % 8];
            a.effects.actors[i].word_5c = words[(i + round * 3) % 8];
        }
        KiGame before = a;
        save(&a, wire);
        assert(!memcmp(&a, &before, sizeof a));
        for (unsigned i = 0; i < 32; ++i) {
            assert((uint16_t)(wire[PRIOR_BYTES + 2 * i] | (unsigned)wire[PRIOR_BYTES + 2 * i + 1]
                                                              << 8) == a.effects.actors[i].decay);
            assert(get(wire + WORD5C_AT + 4 * i) == a.effects.actors[i].word_5c);
        }
        assert(ki_game_load(&b, wire, sizeof wire));
        same(&a, &b);
    }
    /* Every v68 effect-owner byte is retained independently; no reserved-bit policy
     * for those192bytes. The later v69 owner append has its own reserved-bit test. */
    for (unsigned byte = PRIOR_BYTES; byte < OWNER_END; ++byte) {
        memcpy(copy, wire, sizeof copy);
        copy[byte] ^= 0x80;
        hash(copy);
        assert(ki_game_load(&b, copy, sizeof copy));
        uint8_t back[STATE_BYTES];
        save(&b, back);
        assert(!memcmp(copy, back, sizeof back));
        unsigned slot = byte < WORD5C_AT ? (byte - PRIOR_BYTES) / 2 : (byte - WORD5C_AT) / 4;
        if (byte < WORD5C_AT) {
            assert(b.effects.actors[slot].decay ==
                   (uint16_t)(copy[PRIOR_BYTES + 2 * slot] |
                              (unsigned)copy[PRIOR_BYTES + 2 * slot + 1] << 8));
        } else {
            assert(b.effects.actors[slot].word_5c == get(copy + WORD5C_AT + 4 * slot));
        }
    }
    rejected(&b, NULL, sizeof wire);
    rejected(&b, wire, sizeof wire - 1);
    memcpy(copy, wire, sizeof copy);
    put(copy + 4, 67);
    rejected(&b, copy, sizeof copy);
    memcpy(copy, wire, sizeof copy);
    put(copy + 8, STATE_BYTES - 4);
    rejected(&b, copy, sizeof copy);
    memcpy(copy, wire, sizeof copy);
    copy[12] ^= 1;
    rejected(&b, copy, sizeof copy);
    /* Last v67 field is a narrow rawF4 byte, unlike unrestricted new owners. */
    memcpy(copy, wire, sizeof copy);
    put(copy + PRIOR_BYTES - 4, 256);
    hash(copy);
    rejected(&b, copy, sizeof copy);
    memset(copy, 0xa5, sizeof copy);
    assert(!ki_game_save(&a, copy, sizeof copy - 1));
    for (unsigned i = 0; i < sizeof copy; ++i) {
        assert(copy[i] == 0xa5);
    }
}

static unsigned prior(const char *path, const uint8_t *bank) {
    FILE *f = fopen(path, "rb");
    assert(f);
    uint8_t old[PRIOR_BYTES], wire[STATE_BYTES], back[STATE_BYTES];
    unsigned n = 0;
    while (fread(old, 1, sizeof old, f) == sizeof old) {
        assert(get(old) == 0x5347494b && get(old + 4) == 67 && get(old + 8) == PRIOR_BYTES);
        uint32_t h = 2166136261u;
        for (unsigned i = 16; i < sizeof old; ++i) {
            h = (h ^ old[i]) * 16777619u;
        }
        assert(h == get(old + 12));
        KiGame a, b, noise;
        init(&a);
        rejected(&a, old, sizeof old);
        memcpy(wire, old, sizeof old);
        memset(wire + sizeof old, 0, sizeof wire - sizeof old);
        put(wire + 4, CHECKPOINT_VERSION);
        put(wire + 8, STATE_BYTES);
        hash(wire);
        assert(ki_game_load(&a, wire, sizeof wire));
        save(&a, back);
        assert(!memcmp(back, wire, sizeof wire) && !memcmp(back + 16, old + 16, PRIOR_BYTES - 16));
        for (unsigned i = 0; i < 32; ++i) {
            assert(!a.effects.actors[i].decay && !a.effects.actors[i].word_5c);
        }
        assert(ki_game_load(&b, wire, sizeof wire));
        init(&noise);
        for (unsigned tick = 0; tick < 100; ++tick) {
            if (tick == 19 || tick == 63) {
                save(&a, wire);
                assert(ki_game_load(&b, wire, sizeof wire));
            }
            KiTickInput input = {.tick = a.simulation.tick};
            assert(ki_game_step(&a, bank, &input));
            KiTickInput other = {.tick = noise.simulation.tick};
            assert(ki_game_step(&noise, bank, &other));
            assert(ki_game_step(&b, bank, &input));
            same(&a, &b);
        }
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 4);
    return n;
}

static bool draw(void *context, uint32_t *word) {
    unsigned *n = context;
    ++*n;
    *word = 0;
    return true;
}

static void producers(const uint8_t *bank) {
    KiGame g;
    init(&g);
    for (unsigned i = 0; i < 32; ++i) {
        assert(!g.effects.actors[i].decay && !g.effects.actors[i].word_5c);
    }
    for (unsigned victim = 0; victim < 2; ++victim) {
        init(&g);
        uint8_t response[32] = {0};
        response[11] = 1;
        ki_effects_spawn_from(&g.effects, bank, &g.simulation, 1 - victim, victim, 0, response,
                              false, &g.simulation.fighters[1 - victim]);
        assert(g.effects.actors[2].type == 16 && g.effects.actors[2].decay == 8 &&
               !g.effects.actors[2].word_5c);
    }
    for (unsigned full = 0; full < 2; ++full) {
        init(&g);
        for (unsigned i = 2; i < 32; ++i) {
            g.effects.actors[i].type = full ? 1 : 0;
            g.effects.actors[i].decay = 0xffff;
            g.effects.actors[i].word_5c = 0x12345678;
        }
        unsigned slot = ki_effects_allocate(&g.effects);
        assert(slot == (full ? 31 : 2));
        zero(&g.effects.actors[slot]);
        g.effects.actors[slot].type = full ? 1 : 0;
        g.effects.actors[slot].decay = 0xffff;
        g.effects.actors[slot].word_5c = 0xffffffff;
        uint8_t response[32] = {0};
        response[11] = 1;
        ki_effects_spawn_from(&g.effects, bank, &g.simulation, 1, 0, 0, response, false,
                              &g.simulation.fighters[1]);
        assert(g.effects.actors[slot].type == 16 && g.effects.actors[slot].decay == 8 &&
               !g.effects.actors[slot].word_5c);
        /* Full-block successful deletion includes both newly represented owners. */
        KiEffect *e = &g.effects.actors[slot];
        memset(e, 0, sizeof *e);
        e->type = 31;
        e->timer = 31;
        e->decay = 0xffff;
        e->word_5c = 0xffffffff;
        ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
        zero(e);
        assert(ki_game_reset_players(&g, KI_CHARACTER_SPINAL, KI_CHARACTER_FULGORE, 0));
        e = &g.effects.actors[slot];
        e->type = 16;
        e->decay = 0xffff;
        e->word_5c = 0xffffffff;
        unsigned draws = 0;
        KiEffectEmitterResult r =
            ki_effects_emitter_checked(&g.effects, &g.simulation, slot, draw, &draws);
        assert(r.status == KI_EFFECT_EMITTER_CANCELLED && draws == 3);
        zero(e);
    }
    for (unsigned alias = 0; alias < 2; ++alias) {
        for (unsigned raw = 0; raw < 8; ++raw) {
            init(&g);
            if (alias) {
                for (unsigned i = 2; i < 32; ++i) {
                    g.effects.actors[i].type = 1;
                }
            }
            unsigned slot = alias ? 31 : 2, child = alias ? 31 : 3;
            KiEffect *e = &g.effects.actors[slot];
            memset(e, 0, sizeof *e);
            e->type = 16;
            e->victim = 0;
            e->script = 1;
            e->count = 100;
            e->vy = 256;
            e->offset_y = 32;
            e->speed = 512;
            e->decay = halves[raw];
            e->word_5c = 0x12345678;
            uint32_t rng = g.effects.rng;
            ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
            assert(g.effects.rng != rng && !g.effects.errors && g.effects.actors[child].type == 17);
            assert(g.effects.actors[child].decay == (alias ? 0 : halves[raw]) &&
                   !g.effects.actors[child].word_5c);
            if (!alias) {
                assert(e->decay == halves[raw] && e->word_5c == 0x12345678 && e->count == 99);
            }
        }
    }
    init(&g);
    KiEffect *e = &g.effects.actors[2];
    e->type = 17;
    e->timer = 256;
    e->speed = 123;
    e->decay = 0xffff;
    e->word_5c = 0x12345678;
    ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
    assert(e->type == 17 && !e->speed && !e->decay && e->word_5c == 0x12345678 &&
           !g.effects.errors);
    /* An error is not successful deletion: all new raw values are retained. */
    init(&g);
    e = &g.effects.actors[2];
    e->type = 21;
    e->pc = KI_FX_BYTES;
    e->decay = 0xffff;
    e->word_5c = 0xffffffff;
    ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
    assert(!e->type && g.effects.errors == 1 && e->decay == 0xffff && e->word_5c == 0xffffffff);
    /* Existing blood error continuation still reaches its explicit ground SW84. */
    init(&g);
    e = &g.effects.actors[2];
    e->type = 17;
    e->pc = KI_FX_BYTES;
    e->speed = 123;
    e->decay = 0xffff;
    e->word_5c = 0xffffffff;
    ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
    assert(!e->type && g.effects.errors == 1 && !e->speed && !e->decay && e->word_5c == 0xffffffff);
}

static void replay(const uint8_t *bank) {
    KiGame a, b, noise;
    init(&a);
    init(&noise);
    uint8_t wire[STATE_BYTES];
    for (unsigned i = 0; i < 32; ++i) {
        a.effects.actors[i].decay = halves[i % 8];
        a.effects.actors[i].word_5c = words[i % 8];
    }
    a.combat.freeze_ticks = 6;
    save(&a, wire);
    assert(ki_game_load(&b, wire, sizeof wire));
    for (unsigned tick = 0; tick < 100; ++tick) {
        if (tick == 20 || tick == 50 || tick == 80) {
            save(&a, wire);
            assert(ki_game_load(&b, wire, sizeof wire));
        }
        KiTickInput input = {.tick = a.simulation.tick};
        assert(ki_game_step(&a, bank, &input));
        KiTickInput other = {.tick = noise.simulation.tick};
        assert(ki_game_step(&noise, bank, &other));
        assert(ki_game_step(&b, bank, &input));
        same(&a, &b);
        for (unsigned i = 0; i < 32; ++i) {
            assert(a.effects.actors[i].decay == halves[i % 8] &&
                   a.effects.actors[i].word_5c == words[i % 8]);
        }
    }
    assert(!a.combat.freeze_ticks);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && fclose(f) == 0);
    codec();
    producers(bank);
    replay(bank);
    unsigned n = prior(argv[2], bank);
    free(bank);
    printf("effect raw86/5C: 32slots/eight raw patterns/all192 wire bytes, qualified "
           "constructor/copy/ground/full-clear/error owners, transactional codec, %u actual v67 "
           "payloads and500 restored/interleaved ticks PASS; SOURCE-CONDITIONED owners, no full "
           "emitter/GP1 acceptance\n",
           n);
    return 0;
}
