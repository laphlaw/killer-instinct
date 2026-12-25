/* Canonical4C/1C storage and inactive source-conditioned E568..E590 producer.
 * CLI: original rate fixture directory [four concatenated v68 app states].
 * No default caller, original idle binding or native Count acceptance. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PRIOR_BYTES = 94748, IDLE_END = PRIOR_BYTES + 12, STATE_BYTES = 94912 };

static uint32_t get(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8 * i));
    }
}

static void hash(uint8_t *p, size_t size) {
    uint32_t h = 2166136261u;
    for (size_t i = 16; i < size; ++i) {
        h = (h ^ p[i]) * 16777619u;
    }
    put(p + 12, h);
}

static void init(KiGame *g) {
    assert(ki_game_reset_players(g, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
}

static void save(const KiGame *g, uint8_t *p) {
    assert(ki_game_save(g, p, STATE_BYTES) == STATE_BYTES);
    assert(get(p) == 0x5347494bu && get(p + 4) == CHECKPOINT_VERSION && get(p + 8) == STATE_BYTES);
}

static void same(const KiGame *a, const KiGame *b) {
    uint8_t x[STATE_BYTES], y[STATE_BYTES];
    save(a, x);
    save(b, y);
    assert(!memcmp(x, y, sizeof x));
}

static void reject(KiGame *g, const void *p, size_t n) {
    KiGame before = *g;
    assert(!ki_game_load(g, p, n) && !memcmp(g, &before, sizeof before));
}

static void codec(void) {
    const uint32_t rates[] = {0,           1,           0x00d000d0u, 0x01400140u,
                              0x8000ffffu, 0xffff8000u, 0x80000000u, 0xffffffffu};
    const uint8_t groups[] = {0, 1, 127, 128, 255};
    KiGame g, b, other;
    init(&g);
    init(&other);
    assert(ki_game_save(&g, NULL, 0) == STATE_BYTES);
    assert(!g.combat.base_rate[0] && !g.combat.base_rate[1]);
    assert(!g.combat.base_group[0] && !g.combat.base_group[1]);
    uint8_t wire[STATE_BYTES], zero[STATE_BYTES], bad[STATE_BYTES];
    save(&g, zero);
    for (unsigned r = 0; r < 8; ++r) {
        for (unsigned a = 0; a < 5; ++a) {
            for (unsigned c = 0; c < 5; ++c) {
                g.combat.base_rate[0] = rates[r];
                g.combat.base_rate[1] = rates[7 - r];
                g.combat.base_group[0] = groups[a];
                g.combat.base_group[1] = groups[c];
                KiGame before = g;
                save(&g, wire);
                assert(!memcmp(&g, &before, sizeof g));
                assert(!memcmp(wire + 16, zero + 16, PRIOR_BYTES - 16));
                assert(get(wire + PRIOR_BYTES) == rates[r] &&
                       get(wire + PRIOR_BYTES + 4) == rates[7 - r]);
                assert(get(wire + PRIOR_BYTES + 8) ==
                       ((uint32_t)groups[a] | (uint32_t)groups[c] << 8));
                assert(ki_game_load(&b, wire, sizeof wire));
                same(&g, &b);
                assert(!other.combat.base_rate[0] && !other.combat.base_group[1]);
            }
        }
    }
    /* Every retained-rate bit and both packed bytes survive independently. */
    for (unsigned byte = PRIOR_BYTES; byte < IDLE_END - 2; ++byte) {
        memcpy(bad, wire, sizeof bad);
        bad[byte] ^= 0x80;
        hash(bad, sizeof bad);
        assert(ki_game_load(&b, bad, sizeof bad));
        uint8_t back[STATE_BYTES];
        save(&b, back);
        assert(!memcmp(back, bad, sizeof bad));
    }
    for (unsigned byte = IDLE_END - 2; byte < IDLE_END; ++byte) {
        memcpy(bad, wire, sizeof bad);
        bad[byte] = 1;
        hash(bad, sizeof bad);
        reject(&b, bad, sizeof bad);
    }
    memcpy(bad, wire, sizeof bad);
    put(bad + 4, 68);
    reject(&b, bad, sizeof bad);
    memcpy(bad, wire, sizeof bad);
    put(bad + 8, PRIOR_BYTES);
    reject(&b, bad, sizeof bad);
    memcpy(bad, wire, sizeof bad);
    bad[PRIOR_BYTES] ^= 1;
    reject(&b, bad, sizeof bad);
    reject(&b, NULL, sizeof wire);
    reject(&b, wire, sizeof wire - 1);
    reject(&b, wire, PRIOR_BYTES);
    memset(bad, 0xa5, sizeof bad);
    assert(!ki_game_save(&g, bad, sizeof bad - 1));
    for (unsigned i = 0; i < sizeof bad; ++i) {
        assert(bad[i] == 0xa5);
    }
    for (unsigned mask = 0; mask < 4; ++mask) {
        g.combat.base_rate[0] = UINT32_MAX;
        g.combat.base_group[1] = 255;
        assert(ki_game_reset_players(&g, mask & 1, (mask + 1) & 1, mask));
        assert(!g.combat.base_rate[0] && !g.combat.base_rate[1]);
        assert(!g.combat.base_group[0] && !g.combat.base_group[1]);
    }
    g.combat.base_rate[0] = UINT32_MAX;
    g.combat.base_group[1] = 255;
    ki_combat_reset_state(&g.combat);
    assert(!g.combat.base_rate[0] && !g.combat.base_group[1]);
}

typedef struct {
    KiGame *game;
    const KiGame *before;
    unsigned calls;
    uint8_t mode;
    bool fail;
} Read;

static bool read_mode(void *context, uint8_t *value) {
    Read *r = context;
    assert(r->calls == 0);
    ++r->calls;
    /* A checked read must occur before either slot's current or base store. */
    same(r->game, r->before);
    *value = r->fail ? 0xff : r->mode;
    return !r->fail;
}

static void seed(KiGame *g) {
    init(g);
    g->simulation.fighters[0].motion_rate = 0x1234;
    g->simulation.fighters[0].script_rate = 0xfedc;
    g->simulation.fighters[1].motion_rate = 0x5678;
    g->simulation.fighters[1].script_rate = 0x9abc;
    g->combat.base_rate[0] = 0x8000ffffu;
    g->combat.base_rate[1] = 0xffff8000u;
    /* Retained1C is deliberately unequal to the existing current34 owner. */
    g->combat.base_group[0] = 37;
    g->combat.base_group[1] = 255;
    g->combat.players[0].group = 11;
    g->combat.players[1].group = 1;
}

static unsigned producers(const char *directory) {
    char path[4096];
    assert(snprintf(path, sizeof path, "%s/rates.txt", directory) > 0);
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned mode, expected_word, rows = 0;
    while (fscanf(f, "%x %x", &mode, &expected_word) == 2) {
        assert(mode == rows && mode < 256);
        KiGame g, expected, before, restored;
        seed(&g);
        before = g;
        expected = g;
        Read r = {.game = &g, .before = &before, .mode = (uint8_t)mode};
        KiCombatPairRatesResult out =
            ki_combat_pair_rates_initialize_checked(&g.combat, &g.simulation, read_mode, &r);
        assert(out.status == KI_COMBAT_PAIR_RATES_COMPLETE && !out.source_address);
        assert(out.next_source_pc == 0x8800e594u && out.rate_word == expected_word && r.calls == 1);
        for (unsigned p = 0; p < 2; ++p) {
            expected.simulation.fighters[p].motion_rate = (uint16_t)expected_word;
            expected.simulation.fighters[p].script_rate = (uint16_t)(expected_word >> 16);
            expected.combat.base_rate[p] = expected_word;
        }
        same(&g, &expected);
        uint8_t wire[STATE_BYTES];
        save(&g, wire);
        assert(ki_game_load(&restored, wire, sizeof wire));
        same(&g, &restored);
        ++rows;
    }
    assert(feof(f) && !ferror(f) && fclose(f) == 0 && rows == 256);
    for (unsigned failing_mode = 0; failing_mode < 2; ++failing_mode) {
        KiGame g, before;
        seed(&g);
        before = g;
        Read r = {.game = &g, .before = &before, .mode = (uint8_t)failing_mode, .fail = true};
        KiCombatPairRatesResult out =
            ki_combat_pair_rates_initialize_checked(&g.combat, &g.simulation, read_mode, &r);
        assert(out.status == KI_COMBAT_PAIR_RATES_MISSING_625D &&
               out.source_address == 0x8800e568u);
        assert(!out.rate_word && !out.next_source_pc && r.calls == 1);
        same(&g, &before);
        out = ki_combat_pair_rates_initialize_checked(&g.combat, &g.simulation, NULL, &r);
        assert(out.status == KI_COMBAT_PAIR_RATES_MISSING_625D &&
               out.source_address == 0x8800e568u);
        assert(!out.rate_word && !out.next_source_pc && r.calls == 1);
        same(&g, &before);
        out = ki_combat_pair_rates_initialize_checked(NULL, &g.simulation, read_mode, &r);
        assert(out.status == KI_COMBAT_PAIR_RATES_BAD_CONTEXT && r.calls == 1);
        same(&g, &before);
        out = ki_combat_pair_rates_initialize_checked(&g.combat, NULL, read_mode, &r);
        assert(out.status == KI_COMBAT_PAIR_RATES_BAD_CONTEXT && r.calls == 1);
        same(&g, &before);
        /* Failure committed no data; a newly supplied successful read is safe. */
        r.fail = false;
        r.calls = 0;
        out = ki_combat_pair_rates_initialize_checked(&g.combat, &g.simulation, read_mode, &r);
        assert(out.status == KI_COMBAT_PAIR_RATES_COMPLETE && r.calls == 1);
    }
    return rows;
}

static unsigned prior(const char *path) {
    FILE *f = fopen(path, "rb");
    assert(f);
    uint8_t old[PRIOR_BYTES], wire[STATE_BYTES], back[STATE_BYTES];
    unsigned rows = 0;
    while (fread(old, 1, sizeof old, f) == sizeof old) {
        assert(get(old) == 0x5347494bu && get(old + 4) == 68 && get(old + 8) == PRIOR_BYTES);
        memcpy(wire, old, sizeof old);
        hash(wire, sizeof old);
        assert(get(wire + 12) == get(old + 12));
        KiGame g, other, restored;
        init(&g);
        init(&other);
        reject(&g, old, sizeof old);
        /* TEST-ONLY extension for old-prefix preservation; production rejects
         * the old schema and has no backfill, availability flag or converter. */
        memcpy(wire, old, sizeof old);
        memset(wire + sizeof old, 0, STATE_BYTES - sizeof old);
        put(wire + 4, CHECKPOINT_VERSION);
        put(wire + 8, STATE_BYTES);
        hash(wire, sizeof wire);
        assert(ki_game_load(&g, wire, sizeof wire));
        save(&g, back);
        assert(!memcmp(wire, back, sizeof wire) && !memcmp(back + 16, old + 16, PRIOR_BYTES - 16));
        assert(!g.combat.base_rate[0] && !g.combat.base_rate[1]);
        assert(!g.combat.base_group[0] && !g.combat.base_group[1]);
        assert(ki_game_load(&restored, wire, sizeof wire));
        same(&g, &restored);
        g.combat.base_rate[0] = 0x12345678u;
        g.combat.base_group[1] = 255;
        save(&g, wire);
        assert(ki_game_load(&restored, wire, sizeof wire));
        same(&g, &restored);
        assert(!other.combat.base_rate[0] && !other.combat.base_group[1]);
        ++rows;
    }
    assert(feof(f) && !ferror(f) && fclose(f) == 0 && rows == 4);
    return rows;
}

int main(int argc, char **argv) {
    assert(argc == 2 || argc == 3);
    codec();
    unsigned source = producers(argv[1]);
    unsigned states = argc == 3 ? prior(argv[2]) : 0;
    printf("PASS canonical idle owners: %u source rate cases, codec/read failures, %u v68 states\n",
           source, states);
    return 0;
}
