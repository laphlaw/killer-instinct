/* Actual canonical owners and bounded normal caller for C08C..C168.
 * Source boundaries and callback mutations are CONDITIONED native cases;
 * the optional RAM pair is one reused natural containing warm reset. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

enum { BYTES = 94912, PRIOR_BYTES = 94524, COUNTER = 94524, HALF = 94528 };

static uint32_t word(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (i * 8u));
    }
}

static uint32_t digest(const uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    while (n--) {
        h = (h ^ *p++) * 16777619u;
    }
    return h;
}

static void initialize(KiGame *g, uint32_t clock, uint32_t counter, uint16_t half) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    memset(&g->cpu_ai_state, 0xa5, sizeof g->cpu_ai_state);
    memset(g->cpu_ai_output, 0x7b, sizeof g->cpu_ai_output);
    g->cpu_ai_state.reserved[8] = 0;
    g->cpu_ai_state.reserved[9] = 0xb7; /* Adjacent9F11 must not block. */
    g->cpu_ai_state.reserved[10] = g->cpu_ai_state.reserved[11] = 0;
    g->combat.danger_lock = 0;
    g->match_clock = clock;
    g->clock_counter = counter;
    g->clock_half = half;
}

typedef struct {
    KiGame *game;
    const KiGame *before;
    unsigned calls, mutation;
} Observer;

static void warning(void *context, const KiSoundEvent *event) {
    Observer *o = context;
    assert(event->value == 430 && event->source == 0x8800c0e8u && event->direct == 1);
    assert(event->tick == o->game->simulation.tick);
    assert(!memcmp(o->game, o->before, sizeof *o->game)); /* Before all owner stores. */
    ++o->calls;
    if (o->mutation == 1) {
        /* Deliberate observer mutation, not an observed original sound effect. */
        o->game->match_clock = 0x00010000u;
        o->game->clock_counter = UINT32_MAX;
        o->game->clock_half = 0xff00;
    } else if (o->mutation == 2) {
        o->game->match_clock = 0; /* Source finalSW9 becomes reachable. */
    }
}

static void branch_case(uint32_t clock, uint32_t counter, uint16_t half, uint32_t after_clock,
                        uint32_t after_counter, uint16_t after_half, unsigned warn) {
    KiGame g, before, expected;
    initialize(&g, clock, counter, half);
    memcpy(&before, &g, sizeof g);
    memcpy(&expected, &g, sizeof g);
    expected.match_clock = after_clock;
    expected.clock_counter = after_counter;
    expected.clock_half = after_half;
    Observer observer = {&g, &before, 0, 0};
    ki_game_arcade_clock_branch(&g, warning, &observer);
    assert(observer.calls == warn && !memcmp(&g, &expected, sizeof g));
}

static void source_boundaries(void) {
    static const struct {
        uint32_t before, after;
    } borrow[] = {{1, 0},
                  {2, 1},
                  {0x100, 0x46},
                  {0x10000, 0x946},
                  {0x1000000, 0x90946},
                  {UINT32_MAX, 0xfffffffeu},
                  {0x909c0, 0x909bf},
                  {0x90000, 0x80946}};

    for (unsigned i = 0; i < sizeof borrow / sizeof *borrow; ++i) {
        branch_case(borrow[i].before, 42, 0x2100, borrow[i].after, 43, 0x2200, 0);
    }
    branch_case(0, UINT32_MAX, 0xff00, 0, UINT32_MAX, 0xff00, 0);
    branch_case(10, 5, 0, 9, 6, 0x100, 1);
    branch_case(30, 5, 0, 29, 6, 0x100, 1);
    branch_case(50, 5, 0, 49, 6, 0x100, 1);
    branch_case(0x100000au, 5, 0, 0x1000009u, 6, 0x100, 0);
    branch_case(0x100001eu, 5, 0, 0x100001du, 6, 0x100, 0);
    branch_case(0x1000032u, 5, 0, 0x1000031u, 6, 0x100, 0);
    branch_case(2, UINT32_MAX, 0x2200, 1, 0, 0x2200, 0);
    branch_case(2, 7, 0x2201, 1, 8, 0x2301, 0);
    branch_case(2, 7, 0xff00, 1, 8, 0, 0);
    branch_case(2, 7, 0x8001, 1, 8, 0x8101, 0);

    /* Each reached gate prevents warning and ALL three owner updates. The
     * source audit proves load priority; final-state tests do not observe reads. */
    for (unsigned gate = 0; gate < 4; ++gate) {
        KiGame g, before;
        initialize(&g, 10, 17, 0x2100);
        if (!gate) {
            g.combat.danger_lock = 43;
        } else if (gate == 1) {
            g.cpu_ai_state.reserved[8] = 255;
        } else {
            g.cpu_ai_state.reserved[gate == 2 ? 10 : 11] = 1;
        }
        memcpy(&before, &g, sizeof g);
        Observer observer = {&g, &before, 0, 0};
        ki_game_arcade_clock_branch(&g, warning, &observer);
        assert(!observer.calls && !memcmp(&g, &before, sizeof g));
    }
    for (unsigned mutation = 1; mutation <= 2; ++mutation) {
        KiGame g, before, expected;
        initialize(&g, 10, 17, 0x2200);
        memcpy(&before, &g, sizeof g);
        memcpy(&expected, &g, sizeof g);
        expected.match_clock = mutation == 1 ? 0x946u : 9u;
        expected.clock_counter = mutation == 1 ? 0u : 18u;
        expected.clock_half = mutation == 1 ? 0u : 0x2200u;
        Observer observer = {&g, &before, 0, mutation};
        ki_game_arcade_clock_branch(&g, warning, &observer);
        assert(observer.calls == 1 && !memcmp(&g, &expected, sizeof g));
    }
    KiGame silent;
    initialize(&silent, 10, 0, 0);
    ki_game_arcade_clock_branch(&silent, NULL, NULL);
    assert(silent.match_clock == 9 && silent.clock_counter == 1 && silent.clock_half == 0x100);
}

static void lifecycle(void) {
    KiGame g, expected;
    initialize(&g, UINT32_MAX, 0xdeadbeefu, 0x8123);
    memcpy(&expected, &g, sizeof g);
    expected.match_clock = 0x000909c0u;
    expected.clock_counter = 0;
    ki_game_arcade_clock_match_setup(&g);
    assert(!memcmp(&g, &expected, sizeof g));
    g.clock_counter = UINT32_MAX;
    memcpy(&expected, &g, sizeof g);
    expected.match_clock = 0;
    expected.clock_half = 0;
    ki_game_arcade_clock_warm_clear(&g);
    assert(!memcmp(&g, &expected, sizeof g));
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(a, x, sizeof x) == BYTES);
    assert(ki_game_save(b, y, sizeof y) == BYTES && !memcmp(x, y, BYTES));
}

static void codec_restore(void) {
    KiGame a, b, other, before;
    initialize(&a, 0x10000, UINT32_MAX, UINT16_MAX);
    initialize(&other, 10, 321, 0x2200);
    uint8_t x[KI_GAME_STATE_CAPACITY], bad[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&a, x, sizeof x) == BYTES);
    assert(word(x + 4) == CHECKPOINT_VERSION && word(x + 8) == BYTES &&
           word(x + COUNTER) == UINT32_MAX && word(x + HALF) == UINT16_MAX);
    assert(ki_game_load(&b, x, BYTES));
    same(&a, &b);
    memcpy(&before, &b, sizeof b);
    memcpy(bad, x, BYTES);
    put(bad + HALF, 65536);
    put(bad + 12, digest(bad + 16, BYTES - 16));
    assert(!ki_game_load(&b, bad, BYTES) && !memcmp(&b, &before, sizeof b));
    memcpy(bad, x, BYTES);
    put(bad + 4, 62);
    assert(!ki_game_load(&b, bad, BYTES) && !memcmp(&b, &before, sizeof b));
    assert(!ki_game_load(&b, x, PRIOR_BYTES) && !memcmp(&b, &before, sizeof b));
    memset(bad, 0xa5, sizeof bad);
    assert(!ki_game_save(&a, bad, BYTES - 1));
    for (unsigned i = 0; i < sizeof bad; ++i) {
        assert(bad[i] == 0xa5);
    }

    /* Restore pre-call, then interleave another actual game without reseeding
     * any clock owner. Restore the produced state as well as the input state. */
    for (unsigned i = 0; i < 3; ++i) {
        ki_game_arcade_clock_branch(&a, NULL, NULL);
        ki_game_arcade_clock_branch(&other, NULL, NULL);
        ki_game_arcade_clock_branch(&b, NULL, NULL);
        same(&a, &b);
        assert(ki_game_save(&a, x, sizeof x) == BYTES && ki_game_load(&b, x, BYTES));
    }
    assert(a.match_clock == 0x944 && a.clock_counter == 2 && a.clock_half == 0x2ff);
    assert(other.match_clock == 7 && other.clock_counter == 324 && other.clock_half == 0x2200);
    KiInput input[2] = {{0}};
    ki_game_tick(&a, NULL, input);
    ki_game_tick(&other, NULL, input);
    ki_game_tick(&b, NULL, input);
    same(&a, &b);
    assert(a.match_clock == 0x943 && a.clock_counter == 3 &&
           a.clock_half == 0x3ff); /* One automatic normal-path call. */
    assert(ki_game_reset_players(&a, 0, 1, 0) && a.match_clock == 0x909c0 && !a.clock_counter &&
           !a.clock_half);
    assert(other.clock_counter == 325);
}

typedef struct {
    KiGame *game;
    unsigned calls, old_tick, old_hud_tick;
} HookObserver;

static void hook_warning(void *context, const KiSoundEvent *event) {
    HookObserver *o = context;
    KiGame *g = o->game;
    assert(event->value == 430 && event->source == 0x8800c0e8u && event->direct == 1);
    assert(event->tick == g->simulation.tick && g->simulation.tick == o->old_tick + 1);
    assert(g->hud.tick == o->old_hud_tick + 1 && g->previous_held[0] == 2);
    /* Actor/world and existing C020-prefix projections already ran. Clock
     * stores have not: this callback is the original warning boundary. */
    assert(g->combat.finishing.flash_draw == 5 && g->combat.finishing.flash == 4 &&
           g->combat.finishing.tint == 11);
    assert(g->match_clock == 10 && g->clock_counter == 7 && g->clock_half == 0x2100);
    ++o->calls;
}

static void normal_hook(void) {
    KiGame g;
    ki_game_reset(&g);
    assert(!g.match_clock && !g.clock_counter && !g.clock_half);
    assert(ki_game_reset_players(&g, 0, 1, 0));
    assert(g.match_clock == 0x909c0 && !g.clock_counter && !g.clock_half);
    KiInput input[2] = {{0}};
    for (unsigned phase = 0; phase < 3; ++phase) {
        initialize(&g, 2, 7, 0x2100);
        g.combat.round_ticks = phase == 1 ? 19u : 0u;
        g.combat.freeze_ticks = phase == 2 ? 3u : 0u;
        ki_game_tick(&g, NULL, input);
        assert(g.match_clock == 1 && g.clock_counter == 8 && g.clock_half == 0x2200);
    }
    for (unsigned gate = 0; gate < 3; ++gate) {
        initialize(&g, 10, 7, 0x2100);
        if (gate == 0) {
            g.combat.danger_lock = 43;
        } else {
            g.cpu_ai_state.reserved[gate == 1 ? 8 : 11] = 1;
        }
        g.combat.finishing.flash = 5;
        g.combat.finishing.tint = 10;
        g.combat.finishing.tint_target = 20;
        ki_game_tick(&g, NULL, input);
        assert(g.match_clock == 10 && g.clock_counter == 7 && g.clock_half == 0x2100);
        assert(g.combat.finishing.flash_draw == 5 && g.combat.finishing.flash == 4 &&
               g.combat.finishing.tint == 11); /* No duplicate prefix. */
    }
    initialize(&g, 10, 7, 0x2100);
    g.combat.freeze_ticks = 3;
    g.combat.finishing.flash = 5;
    g.combat.finishing.tint = 10;
    g.combat.finishing.tint_target = 20;
    input[0].direction = 1;
    HookObserver observer = {&g, 0, g.simulation.tick, g.hud.tick};
    ki_game_tick_sound(&g, NULL, input, hook_warning, &observer);
    assert(observer.calls == 1 && g.match_clock == 9 && g.clock_counter == 8 &&
           g.clock_half == 0x2200);
}

static void normal_chronology(void) {
    KiGame a, restored, other;
    assert(ki_game_reset_players(&a, 0, 1, 0));
    assert(ki_game_reset_players(&other, 0, 1, 0));
    other.combat.danger_lock = 43;
    KiInput input[2] = {{0}};
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    for (unsigned i = 0; i < 80; ++i) {
        ki_game_tick(&a, NULL, input);
        ki_game_tick(&other, NULL, input);
        if (i == 39) {
            assert(ki_game_save(&a, wire, sizeof wire) == BYTES &&
                   ki_game_load(&restored, wire, BYTES));
        } else if (i > 39) {
            ki_game_tick(&restored, NULL, input);
            same(&a, &restored);
        }
    }
    assert(a.match_clock == 0x90970 && a.clock_counter == 0x50 && a.clock_half == 0x2200);
    ki_game_tick(&a, NULL, input);
    ki_game_tick(&other, NULL, input);
    ki_game_tick(&restored, NULL, input);
    same(&a, &restored);
    assert(a.match_clock == 0x9096f && a.clock_counter == 0x51 && a.clock_half == 0x2200);
    assert(other.match_clock == 0x909c0 && !other.clock_counter && !other.clock_half);
    puts("CONDITIONED native normal chronology: 80+1 calls reproduce retained original "
         "three-owner PRE/POST tuples; actual checkpoint/interleaving, no frame identity claim");
}

static uint32_t original_word(const char *path, long offset) {
    FILE *f = fopen(path, "rb");
    assert(f);
    assert(!fseek(f, 0, SEEK_END) && ftell(f) == 8 * 1024 * 1024);
    assert(!fseek(f, offset, SEEK_SET));
    uint8_t data[4];
    assert(fread(data, 1, sizeof data, f) == sizeof data);
    assert(!fclose(f));
    return word(data);
}

static void retained_reset(const char *root) {
    char pre[1024], post[1024];
    int n = snprintf(pre, sizeof pre, "%s/lifecycle-runtime-v1/pre.bin", root);
    assert(n > 0 && (size_t)n < sizeof pre);
    n = snprintf(post, sizeof post, "%s/lifecycle-runtime-v1/post.bin", root);
    assert(n > 0 && (size_t)n < sizeof post);
    KiGame g, expected;
    initialize(&g, original_word(pre, 0x884f8), original_word(pre, 0x86224),
               (uint16_t)original_word(pre, 0x884fc));
    assert(g.match_clock == 0x70903 && g.clock_counter == 1609 && g.clock_half == 0x2200);
    memcpy(&expected, &g, sizeof g);
    expected.match_clock = original_word(post, 0x884f8);
    expected.clock_counter = original_word(post, 0x86224);
    expected.clock_half = (uint16_t)original_word(post, 0x884fc);
    ki_game_arcade_clock_warm_clear(&g);
    assert(!memcmp(&g, &expected, sizeof g));
    puts("reused natural warm-reset THREE-owner subset exact; native projection only");
}

static void retained_clock_branch(const char *root) {
    char pre[1024], post[1024];
    int n = snprintf(pre, sizeof pre, "%s/match-clock-boundary-runtime-v1/pre.bin", root);
    assert(n > 0 && (size_t)n < sizeof pre);
    n = snprintf(post, sizeof post, "%s/match-clock-boundary-runtime-v1/post.bin", root);
    assert(n > 0 && (size_t)n < sizeof post);
    KiGame g, before, expected;
    initialize(&g, original_word(pre, 0x884f8), original_word(pre, 0x86224),
               (uint16_t)original_word(pre, 0x884fc));
    uint32_t locks = original_word(pre, 0x89f10);
    for (unsigned i = 0; i < 4; ++i) {
        g.cpu_ai_state.reserved[8 + i] = (uint8_t)(locks >> (i * 8u));
    }
    g.combat.danger_lock = (uint8_t)original_word(pre, 0x88521);
    assert(g.match_clock == 0x90970 && g.clock_counter == 0x50 && g.clock_half == 0x2200 &&
           !locks && !g.combat.danger_lock);
    assert(original_word(post, 0x89f10) == locks &&
           (uint8_t)original_word(post, 0x88521) == g.combat.danger_lock);
    memcpy(&before, &g, sizeof g);
    memcpy(&expected, &g, sizeof g);
    expected.match_clock = original_word(post, 0x884f8);
    expected.clock_counter = original_word(post, 0x86224);
    expected.clock_half = (uint16_t)original_word(post, 0x884fc);
    Observer observer = {&g, &before, 0, 0};
    ki_game_arcade_clock_branch(&g, warning, &observer);
    assert(!observer.calls && !memcmp(&g, &expected, sizeof g));
    assert(g.match_clock == 0x9096f && g.clock_counter == 0x51 && g.clock_half == 0x2200);
    puts("natural original C08C->C164 clock=90970->9096F counter=50->51 half=2200 exact; "
         "CONDITIONED native owner mapping with whole-game canaries");
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 2);
    source_boundaries();
    lifecycle();
    codec_restore();
    normal_hook();
    normal_chronology();
    if (argc == 2) {
        retained_reset(argv[1]);
        retained_clock_branch(argv[1]);
    }
    puts("actual clock branch/source boundaries/normal hook/codec/restored suffix checks passed");
    return 0;
}
