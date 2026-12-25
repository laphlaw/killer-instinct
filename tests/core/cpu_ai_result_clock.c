/* Actual native result-clock owner and codec. Optional CLI: absolute directory
 * containing original prefix pre/post-{0,1}.bin. Those comparisons condition
 * the native owner from a prefix; they are not a whole-match replay. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    KiSoundEvent events[2];
    unsigned count;
} Sounds;

static void sound(void *context, const KiSoundEvent *event) {
    Sounds *s = context;
    assert(s->count < 2);
    s->events[s->count++] = *event;
}

static void reset(KiGame *g) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    /* Isolate the countdown from the announcer's independent presentation
     * clocks. These are conditioned native fixtures, not original resets. */
    memset(&g->combat.finishing, 0, sizeof g->combat.finishing);
    memset(&g->combat.announcer, 0, sizeof g->combat.announcer);
    g->simulation.tick = 123;
    g->combat.cpu_mask = 0;
    g->combat.vitals[0].life_q8 = g->combat.vitals[1].life_q8 = 0x7800;
    g->combat.vitals[0].second_bar = g->combat.vitals[1].second_bar = 0;
    g->combat.vitals[0].score = 17;
    g->combat.vitals[1].score = 29;
    /* Unrelated retained owners are canaries, including high raw bytes. */
    g->combat.ai_actors[0].history_cursor = 255;
    g->combat.ai_actors[1].hint.cooldown = 237;
    g->cpu_ai_output[10] = 193;
}

static void call(KiGame *g, bool clock, Sounds *s) {
    KiCombatHooks hooks = {0};
    hooks.sound = sound;
    hooks.sound_context = s;
    ki_combat_announcer_tick(&g->combat, &hooks, &g->simulation, clock);
}

static void same_wire(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n > 16 && ki_game_save(b, y, sizeof y) == n);
    assert(memcmp(x, y, n) == 0);
}

static void counter(unsigned mode, unsigned before, unsigned after) {
    KiGame g, expected;
    reset(&g);
    g.combat.finishing.result_owner = (uint8_t)mode;
    g.combat.finishing.result_ticks = (uint8_t)before;
    memcpy(&expected, &g, sizeof expected);
    expected.combat.finishing.result_ticks = (uint8_t)after;
    Sounds s = {0};
    call(&g, true, &s);
    assert(g.combat.finishing.result_ticks == after);
    assert(s.count == 0);
    assert(memcmp(&g, &expected, sizeof g) == 0);
}

static void refresh(void) {
    KiGame g, expected;
    reset(&g);
    g.combat.finishing.result_owner = 8;
    g.combat.finishing.result_ticks = 0;
    g.combat.finishing.type = 1;
    g.combat.finishing.delay = 2;
    memcpy(&expected, &g, sizeof expected);
    expected.combat.finishing.delay = 1;
    expected.combat.finishing.result_ticks = 194;
    Sounds s = {0};
    call(&g, true, &s);
    assert(memcmp(&g, &expected, sizeof g) == 0 && s.count == 0);
    /* Mode zero bypasses both the refresh and countdown. */
    g.combat.finishing.result_owner = 0;
    memcpy(&expected, &g, sizeof expected);
    call(&g, true, &s);
    assert(memcmp(&g, &expected, sizeof g) == 0 && s.count == 0);
}

static void perfect(unsigned winner, unsigned rejection) {
    KiGame g, expected;
    reset(&g);
    g.combat.finishing.result_owner = (uint8_t)((winner ^ 1u) + 8);
    g.combat.finishing.result_ticks = 101;
    if (rejection == 1) {
        g.combat.cpu_mask = (uint8_t)(1u << winner);
    }
    if (rejection == 2) {
        g.combat.vitals[winner].second_bar = 1;
    }
    if (rejection == 3) {
        g.combat.vitals[winner].life_q8 = 0x77ff;
    }
    bool clock = rejection != 4;
    memcpy(&expected, &g, sizeof expected);
    expected.combat.finishing.result_ticks = 100;
    if (!rejection) {
        expected.combat.vitals[winner].score += 100000;
    }
    Sounds s = {0};
    call(&g, clock, &s);
    assert(memcmp(&g, &expected, sizeof g) == 0);
    assert(s.count == (rejection ? 0u : 2u));
    for (unsigned i = 0; i < s.count; ++i) {
        const KiSoundEvent *e = &s.events[i];
        assert(e->value == (i ? 3517 : 1517));
        assert(e->source == (i ? 0x88002408u : 0x88002400u));
        assert(e->tick == 123 && e->side == winner && e->direct == 1 && e->suppression == 0);
        assert(e->character == g.simulation.fighters[winner].character);
    }
}

static void restored_wrap(void) {
    KiGame a, b, other;
    reset(&a);
    reset(&other);
    a.combat.finishing.result_owner = 8;
    a.combat.finishing.result_ticks = 1;
    other.combat.finishing.result_owner = 9;
    other.combat.finishing.result_ticks = 61;
    Sounds sa = {0}, sb = {0}, so = {0};
    call(&a, true, &sa); /* 1 -> 0; zero must survive actual codec. */
    assert(a.combat.finishing.result_ticks == 0);
    uint8_t data[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&a, data, sizeof data);
    assert(n > 16 && ki_game_load(&b, data, n));
    same_wire(&a, &b);
    call(&other, true, &so);
    assert(other.combat.finishing.result_ticks == 60);
    same_wire(&a, &b);
    call(&a, true, &sa);
    call(&b, true, &sb);
    assert(a.combat.finishing.result_ticks == 255 && b.combat.finishing.result_ticks == 255);
    same_wire(&a, &b);
    n = ki_game_save(&b, data, sizeof data);
    assert(ki_game_load(&b, data, n));
    call(&other, true, &so);
    call(&a, true, &sa);
    call(&b, true, &sb);
    assert(a.combat.finishing.result_ticks == 254 && b.combat.finishing.result_ticks == 254);
    same_wire(&a, &b);
    assert(sa.count == 0 && sb.count == 0 && so.count == 0);
}

static unsigned original_byte(const char *directory, unsigned pair, bool post, long offset) {
    char path[2048];
    int n = snprintf(path, sizeof path, "%s/%s-%u.bin", directory, post ? "post" : "pre", pair);
    assert(n > 0 && (size_t)n < sizeof path);
    FILE *f = fopen(path, "rb");
    assert(f && fseek(f, 0, SEEK_END) == 0 && ftell(f) == 8388608);
    assert(fseek(f, offset, SEEK_SET) == 0);
    int value = fgetc(f);
    assert(value >= 0 && fclose(f) == 0);
    return (unsigned)value;
}

static void original_prefix(const char *directory) {
    assert(directory[0] == '/');
    for (unsigned pair = 0; pair < 2; ++pair) {
        unsigned mode = original_byte(directory, pair, false, 0x88522);
        unsigned before = original_byte(directory, pair, false, 0x88523);
        unsigned after = original_byte(directory, pair, true, 0x88523);
        assert(mode != 0 && original_byte(directory, pair, true, 0x88522) == mode);
        /* Native full-function fixture borrows only this prefix's mode/counter.
         * It deliberately excludes earlier delay-refresh and later branches. */
        counter(mode, before, after);
        if (!pair) {
            assert(before == 0 && after == 255);
        }
        printf("original prefix pair%u: mode=%u counter=%u->%u (conditioned native owners)\n", pair,
               mode, before, after);
    }
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 2);
    counter(0, 0, 0);
    counter(0, 101, 101);
    counter(8, 0, 255);
    counter(9, 1, 0);
    counter(8, 61, 60);
    refresh();
    perfect(0, 0);
    perfect(1, 0);
    for (unsigned rejection = 1; rejection <= 4; ++rejection) {
        perfect(rejection & 1u, rejection);
    }
    restored_wrap();
    if (argc == 2) {
        original_prefix(argv[1]);
    }
    puts("result-clock native owner/bonus/restore checks passed");
    return 0;
}
