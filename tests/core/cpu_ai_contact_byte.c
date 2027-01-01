/* Actual final-contact raw8521 owner. Native contexts are conditioned; the
 * optional original prefix does not claim whole-contact/Count equivalence. */
#include "checkpoint_version.h"
#include "flat_axis_payload.h"
#include "core/game/game.h"
#include "core/combat/combat.c"
#include <stdio.h>

enum { WIRE_BYTES = 94912, OLD_BYTES = 94516, RAW_OFFSET = OLD_BYTES };

static uint32_t word(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t x) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(x >> (8 * i));
    }
}

static void digest(uint8_t *p, size_t n) {
    uint32_t h = 2166136261u;
    for (size_t i = 16; i < n; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    put(p + 12, h);
}

static void reset(KiGame *g) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    g->combat.danger_lock = 197;
    g->cpu_ai_output[10] = 193;
    g->cpu_ai_state.reserved[3] = 237;
}

static void same_wire(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(a, x, sizeof x) == WIRE_BYTES);
    assert(ki_game_save(b, y, sizeof y) == WIRE_BYTES && !memcmp(x, y, WIRE_BYTES));
}

static void rejected(KiGame *g, const uint8_t *data, size_t n) {
    KiGame old;
    memcpy(&old, g, sizeof old);
    assert(!ki_game_load(g, data, n) && !memcmp(g, &old, sizeof old));
}

static void codec(void) {
    KiGame a, b, other;
    reset(&a);
    reset(&other);
    uint8_t data[KI_GAME_STATE_CAPACITY], bad[KI_GAME_STATE_CAPACITY];
    for (unsigned i = 0; i < 3; ++i) {
        a.combat.danger_lock = (uint8_t)(i == 0 ? 0 : i == 1 ? 43 : 255);
        assert(ki_game_save(&a, data, sizeof data) == WIRE_BYTES);
        assert(word(data + 4) == CHECKPOINT_VERSION &&
               word(data + RAW_OFFSET) == a.combat.danger_lock);
        assert(ki_game_load(&b, data, WIRE_BYTES));
        same_wire(&a, &b);
    }
    memcpy(bad, data, WIRE_BYTES);
    put(bad + RAW_OFFSET, 256);
    digest(bad, WIRE_BYTES);
    rejected(&b, bad, WIRE_BYTES);
    memcpy(bad, data, WIRE_BYTES);
    put(bad + RAW_OFFSET, UINT32_MAX);
    digest(bad, WIRE_BYTES);
    rejected(&b, bad, WIRE_BYTES);
    memcpy(bad, data, WIRE_BYTES);
    put(bad + 4, 60);
    rejected(&b, bad, WIRE_BYTES);
    rejected(&b, data, WIRE_BYTES - 1);
    memset(bad, 0xa5, sizeof bad);
    assert(!ki_game_save(&a, bad, WIRE_BYTES - 1));
    for (size_t i = 0; i < sizeof bad; ++i) {
        assert(bad[i] == 0xa5);
    }
    KiGame before;
    memcpy(&before, &other, sizeof before);
    assert(ki_game_reset_players(&a, 0, 2, 0) && a.combat.danger_lock == 0);
    assert(!memcmp(&before, &other, sizeof before));
}

typedef struct {
    KiCombatRuntime *runtime;
    unsigned victim, expected, seen;
} Observer;

static void observed(void *context, const KiSimulation *simulation, unsigned attacker,
                     unsigned victim, const uint8_t *visual, bool blocked,
                     const KiFighter *physical) {
    Observer *o = context;
    (void)simulation;
    (void)visual;
    (void)physical;
    assert(victim == o->victim && attacker == 1u - victim && !blocked);
    assert(o->runtime->danger_lock == o->expected);
    ++o->seen;
}

static void contact(unsigned attacker, unsigned danger, unsigned type, unsigned life,
                    bool publishes) {
    KiGame a, b;
    reset(&a);
    unsigned victim = 1u - attacker;
    a.combat.vitals[victim].life_q8 = life;
    a.combat.vitals[victim].second_bar = 1;
    a.combat.vitals[victim].danger = danger;
    a.combat.finishing.type = (uint8_t)type;
    /* These canonical aliases deliberately disagree with execution projections.
     * Neither lock is an admission guard for the two-store source prefix. */
    a.cpu_ai_state.reserved[8] = (uint8_t)(type ? 0 : 5);
    a.cpu_ai_state.reserved[11] = 128;
    memcpy(&b, &a, sizeof b);
    b.combat.danger_lock = 211;
    unsigned expected = publishes ? (uint8_t)danger : 197u;
    Observer o = {&a.combat, victim, expected, 0};
    uint8_t credited[4] = {1, 0xff, 0xff, 0xff}; /* Selector ran before contact. */
    KiCombatHooks hooks = {.context = &o, .hit = observed, .contact_attacker = credited};
    apply_hit(&a.combat, &hooks, &a.simulation, attacker, 1, NULL);
    assert(word(credited) == 0x8808bc00u + 256u * attacker);
    apply_hit(&b.combat, NULL, &b.simulation, attacker, 1, NULL);
    assert(o.seen == 1 && a.combat.danger_lock == expected);
    assert((a.combat.hit_event.damage_q8 > life) == (life == 1));
    assert(a.cpu_ai_output[10] == 193 && a.cpu_ai_state.reserved[3] == 237);
    assert(a.combat.finish_committed == ((danger && life == 1) ? (uint8_t)danger : 0u));
    assert(!(a.combat.players[0].error | a.combat.players[1].error | a.effects.errors));
    if (publishes) {
        assert(b.combat.danger_lock == (uint8_t)danger);
    } else {
        assert(b.combat.danger_lock == 211);
    }
    b.combat.danger_lock = a.combat.danger_lock;
    assert(!memcmp(&a, &b, sizeof a)); /* New byte does not affect other owners. */
}

static void retained(void) {
    KiGame a, b, other;
    reset(&a);
    reset(&other);
    a.combat.vitals[1].life_q8 = 1;
    a.combat.vitals[1].second_bar = 1;
    a.combat.vitals[1].danger = 43;
    apply_hit(&a.combat, NULL, &a.simulation, 0, 1, NULL);
    assert(a.combat.danger_lock == 43);
    uint8_t wire[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&a, wire, sizeof wire) == WIRE_BYTES && ki_game_load(&b, wire, WIRE_BYTES));
    other.combat.danger_lock = 255;
    for (unsigned i = 0; i < 2; ++i) {
        a.combat.vitals[1].life_q8 = b.combat.vitals[1].life_q8 = 0x7800;
        a.combat.vitals[1].danger = b.combat.vitals[1].danger = 0;
        apply_hit(&a.combat, NULL, &a.simulation, 0, 1, NULL);
        apply_hit(&other.combat, NULL, &other.simulation, 1, 1, NULL);
        apply_hit(&b.combat, NULL, &b.simulation, 0, 1, NULL);
        assert(a.combat.danger_lock == 43 && b.combat.danger_lock == 43 &&
               other.combat.danger_lock == 255);
        same_wire(&a, &b);
        assert(ki_game_save(&b, wire, sizeof wire) == WIRE_BYTES &&
               ki_game_load(&b, wire, WIRE_BYTES));
    }
}

static void original(const char *directory) {
    uint8_t raw[2][2];
    for (unsigned post = 0; post < 2; ++post) {
        char path[2048];
        int n = snprintf(path, sizeof path, "%s/%s.bin", directory, post ? "post" : "pre");
        assert(directory[0] == '/' && n > 0 && (size_t)n < sizeof path);
        FILE *f = fopen(path, "rb");
        assert(f && fseek(f, 0, SEEK_END) == 0 && ftell(f) == 0x800000);
        assert(fseek(f, 0x88520, SEEK_SET) == 0 && fread(raw[post], 1, 2, f) == 2 && !fclose(f));
    }
    assert(raw[0][0] == 0 && raw[0][1] == 0 && raw[1][0] == 43 && raw[1][1] == 43);
    contact(1, raw[1][1], 0, 1, true);
    puts("original natural prefix raw43 mapped CONDITIONED into native final-contact owners");
}

/* The v60 fixture retains type21's dead slot2 fields after bank PC642/0,20.
 * Source04574->0457C->045AC->054D0 requires the accepted full-clear repair.
 * Assert the exact historical actor and exact current clear before comparing
 * every remaining payload byte; this is not an inactive-slot exclusion. */
static void historical_terminal_clear(uint8_t *prior, const uint8_t *current, unsigned tick) {
    if (tick < 60) {
        return;
    }
    assert(tick <= 100);
    static const uint32_t old_slot2[59] = {
        [0] = 79614, [1] = 25088, [2] = 68608, [5] = 13373804, [6] = 7446892, [7] = 4345, [8] = 256,
        [13] = 642,  [14] = 6,    [15] = 11,   [17] = 3,       [19] = 1,      [27] = 1,   [30] = 4};
    for (unsigned i = 0; i < 59; ++i) {
        assert(word(prior + 33040 + 4 * i) == old_slot2[i]);
        assert(word(current + 33040 + 4 * i) == 0);
    }
    memset(prior + 33040, 0, sizeof old_slot2); /* Never modifies the retained fixture. */
}

static void old_payloads(const char *bank_path, const char *input_path, const char *prior_path) {
    static uint8_t bank[KI_FX_BYTES];
    uint8_t prior[OLD_BYTES], current[WIRE_BYTES];
    FILE *f = fopen(bank_path, "rb");
    assert(f && fread(bank, 1, sizeof bank, f) == sizeof bank && !fclose(f));
    FILE *in = fopen(input_path, "r"), *old = fopen(prior_path, "rb");
    KiGame g;
    assert(in && old && ki_game_reset_players(&g, 0, 1, 0));
    for (unsigned i = 0; i <= 100; ++i) {
        assert(fread(prior, 1, sizeof prior, old) == sizeof prior && word(prior + 4) == 60);
        rejected(&g, prior, sizeof prior);
        assert(ki_game_save(&g, current, sizeof current) == sizeof current);
        historical_terminal_clear(prior, current, i);
        flat_axis_publication(prior, current, i);
        assert(!memcmp(prior + 16, current + 16, OLD_BYTES - 16) &&
               word(current + RAW_OFFSET) == 0);
        if (i == 59) {
            const KiEffect *effect = &g.effects.actors[2];
            assert(effect->type == 21 && effect->pc == 642 && effect->timer == 0 &&
                   !g.effects.errors);
            assert(bank[KI_FX_SCRIPTS + 642] == 0 && bank[KI_FX_SCRIPTS + 643] == 20);
        }
        if (i < 100) {
            unsigned a, b;
            assert(fscanf(in, "%u %u", &a, &b) == 2);
            KiTickInput tick = {.tick = g.simulation.tick, .held = {(uint16_t)a, (uint16_t)b}};
            assert(ki_game_step(&g, bank, &tick));
        }
    }
    assert(fgetc(old) == EOF && !fclose(old) && !fclose(in));
    puts("101 v60 payloads match9544500 bytes except574 exact proved terminal-clear words; actual "
         "v60 rejected transactionally");
}

int main(int argc, char **argv) {
    assert(argc == 1 || argc == 2 || argc == 5);
    codec();
    for (unsigned p = 0; p < 2; ++p) {
        contact(p, 43, 0, 1, true);
        contact(p, 255, 0, 1, true);
        contact(p, 0, 0, 1, false);
        contact(p, 256, 0, 1, false);
        contact(p, 300, 0, 1, true);
        contact(p, 43, 1, 1, true);
        contact(p, 43, 1, 0x3000, false); /* Exact damage equality is not negative. */
        contact(p, 43, 0, 0x7800, false);
    }
    retained();
    if (argc >= 2) {
        original(argv[1]);
    }
    if (argc == 5) {
        old_payloads(argv[2], argv[3], argv[4]);
    }
    puts("contact raw byte/source qualification/codec/retention checks passed");
    return 0;
}
