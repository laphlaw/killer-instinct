/* Source-word emitter prefix only; default effect updates remain separate.
 * CLI: immutable effects-bank source-prefix corpus. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { STATE_BYTES = 94912 };

typedef struct {
    uint32_t words[3], state;
    unsigned attempts, successes, fail_at;
    const KiEffectsState *pool, *before;
} Rng;

static bool draw(void *opaque, uint32_t *word) {
    Rng *r = opaque;
    assert(r->attempts < 3);
    assert(!memcmp(r->pool, r->before, sizeof(*r->pool)));
    unsigned i = r->attempts++;
    if (r->fail_at == i + 1) {
        *word = 0xdeadbeefu;
        return false;
    }
    *word = r->words[i];
    r->state = *word;
    ++r->successes;
    return true;
}

static KiEffect seeded(unsigned owner) {
    KiEffect e;
    memset(&e, 0x5a, sizeof e);
    e.type = 16;
    e.victim = owner;
    e.script = 1;
    e.owner = 0;
    e.character = KI_CHARACTER_COMBO;
    e.count = 255;
    e.palette = 7;
    e.sx = 0x12345678;
    e.spread_y = 11;
    e.spread_speed = 19;
    e.angle_min = 73;
    e.angle_max = 9;
    return e;
}

static void initialize(KiGame *g, unsigned slot, unsigned owner, unsigned character, bool full) {
    assert(ki_game_reset_players(g, owner ? KI_CHARACTER_COMBO : character,
                                 owner ? character : KI_CHARACTER_FULGORE, 0));
    for (unsigned i = 2; i < 32; ++i) {
        memset(&g->effects.actors[i], 0x33, sizeof(KiEffect));
        g->effects.actors[i].type = full ? 17 : 0;
        g->effects.actors[i].victim = 0;
        g->effects.actors[i].script = 0;
    }
    g->effects.actors[slot] = seeded(owner);
    g->effects.active = full ? 30 : 1;
    g->effects.peak = 31;
}

static void cleared(const KiEffect *e) {
    const unsigned char *p = (const unsigned char *)e;
    for (size_t i = 0; i < sizeof *e; ++i) {
        assert(!p[i]);
    }
}

static void isolated(const KiEffectsState *before, const KiEffectsState *after, unsigned slot,
                     bool cancel) {
    KiEffectsState expected = *before;
    if (cancel) {
        memset(&expected.actors[slot], 0, sizeof(KiEffect));
    }
    assert(!memcmp(&expected, after, sizeof expected));
}

static void same_game(const KiGame *a, const KiGame *b) {
    uint8_t x[STATE_BYTES], y[STATE_BYTES];
    assert(ki_game_save(a, x, sizeof x) == sizeof x);
    assert(ki_game_save(b, y, sizeof y) == sizeof y && !memcmp(x, y, sizeof x));
}

static Rng rng(const KiEffectsState *pool, const KiEffectsState *before, const uint32_t words[3],
               unsigned fail) {
    Rng r = {.state = 0x87654321, .fail_at = fail, .pool = pool, .before = before};
    memcpy(r.words, words, sizeof r.words);
    return r;
}

static unsigned corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned slot, owner, original, vertical, speed, minimum, maximum, cancel, n = 0;
    uint32_t words[3], t4, t5, t1;
    while (fscanf(f, "%u %u %u %u %u %u %u %u %u %u %u %u %u %u", &slot, &owner, &original,
                  &vertical, &speed, &minimum, &maximum, &words[0], &words[1], &words[2], &t4, &t5,
                  &t1, &cancel) == 14) {
        KiGame g, resumed;
        unsigned character = ki_character_native(original);
        assert(character < KI_CHARACTER_COUNT);
        initialize(&g, slot, owner, character, slot == 31);
        KiEffect *e = &g.effects.actors[slot];
        e->spread_y = (uint8_t)vertical;
        e->spread_speed = (uint8_t)speed;
        e->angle_min = (uint8_t)minimum;
        e->angle_max = (uint8_t)maximum;
        KiEffectsState before = g.effects;
        uint8_t bytes[STATE_BYTES];
        assert(ki_game_save(&g, bytes, sizeof bytes) == sizeof bytes &&
               ki_game_load(&resumed, bytes, sizeof bytes));
        KiEffectsState restored_before = resumed.effects;
        Rng a = rng(&g.effects, &before, words, 0),
            b = rng(&resumed.effects, &restored_before, words, 0);
        KiEffectEmitterResult x =
            ki_effects_emitter_checked(&g.effects, &g.simulation, slot, draw, &a);
        KiEffectEmitterResult y =
            ki_effects_emitter_checked(&resumed.effects, &resumed.simulation, slot, draw, &b);
        assert(!memcmp(&x, &y, sizeof x));
        assert(x.status ==
               (cancel ? KI_EFFECT_EMITTER_CANCELLED : KI_EFFECT_EMITTER_STOPPED_EMISSION));
        assert(x.source_address == (cancel ? 0 : 0x88004298u) && !x.random_caller &&
               x.draws_completed == 3 && x.victim_slot == owner);
        assert(!memcmp(x.random_words, words, sizeof words) && x.vertical_spread_t4 == t4 &&
               x.speed_spread_t5 == t5 && x.angle_t1 == t1);
        assert(a.attempts == 3 && a.successes == 3 && a.state == words[2] && b.state == a.state);
        isolated(&before, &g.effects, slot, cancel != 0);
        same_game(&g, &resumed);
        if (cancel) {
            cleared(&g.effects.actors[slot]);
        }
        ++n;
    }
    assert(!ferror(f) && feof(f) && fclose(f) == 0 && n == 192);
    return n;
}

static void failures(void) {
    static const uint32_t words[] = {0, 0xffffff01u, 0xabcdef00u};
    static const uint32_t callers[] = {0x8800420cu, 0x88004228u, 0x88004244u};
    for (unsigned slot = 2; slot <= 31; slot += 29) {
        for (unsigned owner = 0; owner < 2; ++owner) {
            for (unsigned spinal = 0; spinal < 2; ++spinal) {
                for (unsigned fail = 1; fail <= 3; ++fail) {
                    KiGame g, clean;
                    initialize(&g, slot, owner, spinal ? KI_CHARACTER_SPINAL : KI_CHARACTER_COMBO,
                               true);
                    clean = g;
                    KiEffectsState before = g.effects;
                    Rng r = rng(&g.effects, &before, words, fail);
                    uint8_t bytes[STATE_BYTES];
                    assert(ki_game_save(&g, bytes, sizeof bytes) == sizeof bytes);
                    KiEffectEmitterResult x =
                        ki_effects_emitter_checked(&g.effects, &g.simulation, slot, draw, &r);
                    assert(x.status == KI_EFFECT_EMITTER_MISSING_RANDOM &&
                           x.source_address == 0x88005bf0u && x.random_caller == callers[fail - 1]);
                    assert(x.draws_completed == fail - 1 && r.attempts == fail &&
                           r.successes == fail - 1);
                    assert(r.state == (fail == 1 ? 0x87654321u : words[fail - 2]));
                    for (unsigned i = 0; i < 3; ++i) {
                        assert(x.random_words[i] == (i < fail - 1 ? words[i] : 0));
                    }
                    assert(x.vertical_spread_t4 == (fail > 1 ? ((words[0] & 255) * 11u) >> 4 : 0));
                    assert(x.speed_spread_t5 == (fail > 2 ? ((words[1] & 255) * 19u) >> 4 : 0) &&
                           !x.angle_t1);
                    isolated(&before, &g.effects, slot, false);
                    same_game(&g, &clean);
                    /* Retry only after restoring BOTH complete pool/game and external RNG. */
                    assert(ki_game_load(&g, bytes, sizeof bytes));
                    KiEffectsState retry_before = g.effects;
                    r = rng(&g.effects, &retry_before, words, 0);
                    Rng reference = rng(&clean.effects, &before, words, 0);
                    x = ki_effects_emitter_checked(&g.effects, &g.simulation, slot, draw, &r);
                    KiEffectEmitterResult y = ki_effects_emitter_checked(
                        &clean.effects, &clean.simulation, slot, draw, &reference);
                    assert(!memcmp(&x, &y, sizeof x) && r.state == reference.state &&
                           r.successes == reference.successes);
                    same_game(&g, &clean);
                }
            }
        }
    }
}

static void admission(void) {
    KiGame g;
    initialize(&g, 31, 0, KI_CHARACTER_SPINAL, true);
    KiEffectsState before = g.effects;
    static const uint32_t words[] = {0, 0, 0};
    Rng r = rng(&g.effects, &before, words, 0);
    KiEffectEmitterResult x = ki_effects_emitter_checked(NULL, &g.simulation, 31, draw, &r);
    assert(x.status == KI_EFFECT_EMITTER_BAD_CONTEXT && !r.attempts);
    x = ki_effects_emitter_checked(&g.effects, NULL, 31, draw, &r);
    assert(x.status == KI_EFFECT_EMITTER_BAD_CONTEXT && !r.attempts);
    for (unsigned i = 0; i < 3; ++i) {
        static const unsigned slots[] = {0, 1, 32};
        x = ki_effects_emitter_checked(&g.effects, &g.simulation, slots[i], draw, &r);
        assert(x.status == KI_EFFECT_EMITTER_BAD_CONTEXT && !r.attempts);
    }
    g.effects.actors[31].type = 17;
    x = ki_effects_emitter_checked(&g.effects, &g.simulation, 31, draw, &r);
    assert(x.status == KI_EFFECT_EMITTER_BAD_CONTEXT && !r.attempts);
    g.effects = before;
    x = ki_effects_emitter_checked(&g.effects, &g.simulation, 31, NULL, NULL);
    assert(x.status == KI_EFFECT_EMITTER_MISSING_RANDOM && x.source_address == 0x88005bf0u &&
           x.random_caller == 0x8800420cu && !x.draws_completed);
    isolated(&before, &g.effects, 31, false);
    static const unsigned owners[] = {2, 255, 256, 0xffffffffu};
    for (unsigned i = 0; i < 4; ++i) {
        g.effects.actors[31].victim = owners[i];
        before = g.effects;
        r = rng(&g.effects, &before, words, 0);
        x = ki_effects_emitter_checked(&g.effects, &g.simulation, 31, draw, &r);
        assert(x.status == KI_EFFECT_EMITTER_MISSING_VICTIM &&
               x.source_address == (owners[i] > 255 ? 0x88004274u : 0x88004288u));
        assert(x.draws_completed == 3 && x.victim_slot == owners[i] && r.successes == 3);
        isolated(&before, &g.effects, 31, false);
    }
    g.effects.actors[31].victim = 0;
    g.simulation.fighters[0].character = KI_CHARACTER_COUNT;
    before = g.effects;
    r = rng(&g.effects, &before, words, 0);
    x = ki_effects_emitter_checked(&g.effects, &g.simulation, 31, draw, &r);
    assert(x.status == KI_EFFECT_EMITTER_MISSING_VICTIM && x.source_address == 0x88004288u &&
           r.successes == 3);
    isolated(&before, &g.effects, 31, false);
}

static void restored_ticks(const uint8_t *bank) {
    KiGame a, b, noise;
    assert(ki_game_reset_players(&a, KI_CHARACTER_SPINAL, KI_CHARACTER_COMBO, 0));
    b = a;
    assert(ki_game_reset_players(&noise, KI_CHARACTER_CINDER, KI_CHARACTER_FULGORE, 0));
    static const uint32_t words[] = {0, 0xffu, 0x80000000u};
    uint32_t external = 0x87654321u;
    for (unsigned tick = 0; tick < 12; ++tick) {
        if (tick % 4 == 0) {
            a.effects.actors[31] = seeded(0);
            b.effects.actors[31] = seeded(0);
            uint8_t bytes[STATE_BYTES];
            assert(ki_game_save(&a, bytes, sizeof bytes) == sizeof bytes &&
                   ki_game_load(&b, bytes, sizeof bytes));
            KiEffectsState before = a.effects, restored_before = b.effects;
            Rng x = rng(&a.effects, &before, words, 0),
                y = rng(&b.effects, &restored_before, words, 0);
            x.state = y.state = external;
            KiEffectEmitterResult rx =
                ki_effects_emitter_checked(&a.effects, &a.simulation, 31, draw, &x);
            KiTickInput other = {noise.simulation.tick, {0, 0}, {0, 0}};
            assert(ki_game_step(&noise, bank, &other));
            KiEffectEmitterResult ry =
                ki_effects_emitter_checked(&b.effects, &b.simulation, 31, draw, &y);
            assert(rx.status == KI_EFFECT_EMITTER_CANCELLED && !memcmp(&rx, &ry, sizeof rx) &&
                   x.state == y.state);
            external = x.state;
        }
        KiTickInput input = {a.simulation.tick, {0, 0}, {0, 0}};
        assert(ki_game_step(&a, bank, &input) && ki_game_step(&b, bank, &input));
        same_game(&a, &b);
        assert(!a.effects.errors && !b.effects.errors);
    }
}

static void default_path(const uint8_t *bank, unsigned victim) {
    KiGame g;
    assert(ki_game_reset_players(&g, victim, KI_CHARACTER_COMBO, 0));
    KiEffect *e = &g.effects.actors[2];
    e->type = 16;
    e->victim = 0;
    e->count = 2;
    e->script = 1;
    e->vy = 256;
    e->speed = 512;
    e->angle_max = 255;
    e->dx = 256;
    uint32_t prior = g.effects.rng;
    ki_effects_tick_actors(&g.effects, bank, &g.simulation, NULL, NULL);
    if (victim == KI_CHARACTER_SPINAL) {
        assert(g.effects.rng != prior && !memcmp(e, &(KiEffect){0}, sizeof *e) &&
               !g.effects.errors);
        return;
    }
    assert(g.effects.rng != prior && g.effects.actors[2].type == 16 &&
           g.effects.actors[2].count == 1 && !g.effects.errors);
}

int main(int argc, char **argv) {
    assert(argc == 3);
    FILE *f = fopen(argv[1], "rb");
    assert(f);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank && fread(bank, 1, KI_FX_BYTES, f) == KI_FX_BYTES && fclose(f) == 0);
    unsigned n = corpus(argv[2]);
    failures();
    admission();
    restored_ticks(bank);
    default_path(bank, KI_CHARACTER_SPINAL);
    default_path(bank, KI_CHARACTER_SABREWULF);
    free(bank);
    printf(
        "checked emitter: %u source-prefix cases, failed draws1/2/3 and wide/unbound owners, full "
        "clears/codec/12 restored interleaved ticks/default isolation PASS; SOURCE-CONDITIONED\n",
        n);
    return 0;
}
