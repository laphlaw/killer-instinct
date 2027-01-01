/* Live raw32 transport (AI-07.38): ki_game_step_raw publishes the original7280
 * span verbatim. Arguments: effects bank, then deterministic "held1 held2" input
 * files. Sampler-derived words (original08234 algebra over the current working
 * low half) must reproduce ki_game_step exactly, except where raw mode's
 * original02880 selector (AI-07.39) replaces a word in the first-bar window
 * (6229 set) with0, 0x100 or0x200: the actor's 02cec mask then records that
 * replacement (vitals.last_input_mask, no other consumer). The canonical span
 * (cpu_ai_output, not a legacy owner) may also hold a frozen tick's unrestored
 * zero word or a zero replacement's cleared release (02990). Source-only raw words keep the
 * bits the legacy KiTickInput boundary cannot carry. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t *bank;
static uint8_t wire_a[KI_GAME_STATE_CAPACITY], wire_b[KI_GAME_STATE_CAPACITY];

static uint8_t *read_file(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long n = ftell(file);
    assert(n > 0);
    rewind(file);
    uint8_t *data = malloc((size_t)n);
    assert(data && fread(data, 1, (size_t)n, file) == (size_t)n);
    fclose(file);
    return data;
}

static void put32(uint8_t *p, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(v >> (8u * i));
    }
}

/* Native KiTickInput bits (left1 right2 up4 down8 attacks<<4) to original order. */
static uint16_t original_held(unsigned native) {
    return (uint16_t)(((native >> 4) & 63u) | (native & 4 ? 64u : 0) | (native & 8 ? 128u : 0) |
                      (native & 1 ? 256u : 0) | (native & 2 ? 512u : 0));
}

static void same(const KiGame *a, const KiGame *b) {
    size_t n = ki_game_save(a, wire_a, sizeof wire_a);
    assert(n && n == ki_game_save(b, wire_b, sizeof wire_b) && !memcmp(wire_a, wire_b, n));
}

/* 08234 algebra: low16 new, high16 new&~old, release old&~new (old = current
 * working low half, which may hold a suppressed or CPU word). */
static void sampled_span(const KiGame *g, const unsigned native[2], uint8_t span[14]) {
    memset(span, 0, 14);
    for (unsigned p = 0; p < 2; ++p) {
        uint16_t now = original_held(native[p]), old = g->combat.input.held[p];
        put32(span + p * 4, now | (uint32_t)(uint16_t)(now & ~old) << 16);
        uint16_t release = (uint16_t)(old & ~now);
        span[8 + p * 4] = (uint8_t)release;
        span[9 + p * 4] = (uint8_t)(release >> 8);
    }
}

static unsigned retreat_masks, span_effects;

/* Legacy keeps the held view where the original replacement word applies. */
static void same_except_retreat(const KiGame *legacy, const KiGame *raw) {
    static KiGame view;
    view = *legacy;
    for (unsigned p = 0; p < 2; ++p) {
        unsigned *mask = &view.combat.vitals[p].last_input_mask;
        unsigned want = raw->combat.vitals[p].last_input_mask;
        if (*mask == want) {
            continue;
        }
        assert(raw->combat.round_6229 && !(want & ~12u) && (want & 12u) != 12u);
        *mask = want;
        ++retreat_masks;
    }
    for (unsigned p = 0; p < 2; ++p) {
        const uint8_t *was = view.cpu_ai_output, *now = raw->cpu_ai_output;
        bool word = !memcmp(was + p * 4, now + p * 4, 4);
        bool zero_word = !now[p * 4] && !now[p * 4 + 1] && !now[p * 4 + 2] && !now[p * 4 + 3];
        bool release = !memcmp(was + 8 + p * 4, now + 8 + p * 4, p ? 2 : 4);
        bool zero_release = !now[8 + p * 4] && !now[9 + p * 4] && (p || (!now[10] && !now[11]));
        assert((word || zero_word) && (release || zero_release));
        if (!word || !release) {
            ++span_effects;
        }
    }
    memcpy(view.cpu_ai_output, raw->cpu_ai_output, sizeof view.cpu_ai_output);
    same(&view, raw);
}

static unsigned equivalence(const char *path) {
    FILE *input = fopen(path, "r");
    assert(input);
    static KiGame a, b;
    assert(ki_game_reset_players(&a, 0, 1, 0) && ki_game_reset_players(&b, 0, 1, 0));
    unsigned h[2], tick = 0, opposing = 0;
    while (fscanf(input, "%u %u", &h[0], &h[1]) == 2) {
        assert(h[0] < 1024 && h[1] < 1024);
        opposing += (h[0] & 3) == 3 || (h[1] & 3) == 3;
        uint8_t span[14];
        sampled_span(&b, h, span);
        memcpy(a.cpu_ai_output, span, sizeof span); /* Same canonical span on both. */
        KiTickInput record = {.tick = tick, .held = {(uint16_t)h[0], (uint16_t)h[1]}};
        assert(ki_game_step(&a, bank, &record));
        assert(ki_game_step_raw(&b, bank, tick, span, NULL, NULL, NULL, NULL, NULL));
        same_except_retreat(&a, &b);
        a.combat.vitals[0].last_input_mask = b.combat.vitals[0].last_input_mask;
        a.combat.vitals[1].last_input_mask = b.combat.vitals[1].last_input_mask;
        memcpy(a.cpu_ai_output, b.cpu_ai_output, sizeof a.cpu_ai_output);
        ++tick;
    }
    fclose(input);
    assert(!opposing); /* Fixtures never hold left+right; otherwise raw keeps both. */
    return tick;
}

static uint32_t sample(const KiGame *g, unsigned p) {
    return g->combat.input.samples[p][(g->combat.input.cursor + 255u) & 255u];
}

static void raw_only(void) {
    static KiGame g, before, restored;
    assert(ki_game_reset_players(&g, 0, 1, 0));
    uint8_t span[14] = {0};
    /* Natural pass1 rows618..620: P2 00020180 three times, release0. */
    put32(span + 4, 0x00020180u);
    for (unsigned i = 0; i < 3; ++i) {
        assert(ki_game_step_raw(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
        assert(sample(&g, 1) == 0x00020180u && !sample(&g, 0));
        assert(g.combat.input.held[1] == 0x0180 && g.combat.input.pressed[1] == 0x0002);
        assert(!memcmp(g.cpu_ai_output, span, sizeof span));
    }
    assert(g.previous_held[1] == (1u | 8u)); /* Legacy view: left+down. */
    /* CPU entry ebcc clears release: dropping held LP keeps working release0. */
    memset(span, 0, sizeof span);
    put32(span + 4, 0x00010001u);
    assert(ki_game_step_raw(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
    put32(span + 4, 0);
    assert(ki_game_step_raw(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
    assert(!g.combat.input.released[1] && !g.combat.input.held[1]);
    /* Supplied release is published as is, even contradicting held. */
    span[12] = 0x3f;
    span[13] = 0x80;
    assert(ki_game_step_raw(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
    assert(g.combat.input.released[1] == 0x803f);
    /* Opposing directions and upper bits stay in history/working owners. */
    memset(span, 0, sizeof span);
    put32(span, 0xfc00ff00u);
    assert(ki_game_step_raw(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
    assert(sample(&g, 0) == 0xfc00ff00u && g.combat.input.held[0] == 0xff00 &&
           g.combat.input.pressed[0] == 0xfc00);
    assert(!(g.previous_held[0] & 3)); /* Normalized view cancels left+right. */
    /* Rejections leave the whole game unchanged. */
    before = g;
    assert(!ki_game_step_raw(&g, bank, g.simulation.tick + 1, span, NULL, NULL, NULL, NULL, NULL));
    int bad[2] = {4, -1};
    assert(!ki_game_step_raw(&g, bank, g.simulation.tick, span, bad, NULL, NULL, NULL, NULL));
    assert(!ki_game_step_raw(&g, bank, g.simulation.tick, NULL, NULL, NULL, NULL, NULL, NULL));
    same(&g, &before);
    assert(!memcmp(&g, &before, sizeof g));
    /* Restore and continue: identical suffix. */
    size_t n = ki_game_save(&g, wire_a, sizeof wire_a);
    assert(n && ki_game_load(&restored, wire_a, n));
    for (unsigned i = 0; i < 40; ++i) {
        put32(span, 0x00010000u * (i & 1) | (i & 4 ? 0x200u : 0));
        put32(span + 4, 0x00020180u);
        assert(ki_game_step_raw(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
        assert(ki_game_step_raw(&restored, bank, restored.simulation.tick, span, NULL, NULL, NULL,
                                NULL, NULL));
        same(&g, &restored);
    }
    /* The caller may pass the canonical owner itself. */
    assert(ki_game_step_raw(&g, bank, g.simulation.tick, g.cpu_ai_output, NULL, NULL, NULL, NULL,
                            NULL));
    assert(sample(&g, 1) == 0x00020180u);
}

static void jump_attack(void) {
    static KiGame g;
    for (unsigned attack = 0; attack < 2; ++attack) {
        assert(ki_game_reset_players(&g, KI_CHARACTER_FULGORE, KI_CHARACTER_SPINAL, 0));
        uint8_t span[14] = {0};
        put32(span + 4, 0x01400140u | (attack ? 0x40004u : 0));
        int start = g.simulation.fighters[1].x_q8;
        assert(ki_game_step_raw(&g, bank, g.simulation.tick, span, NULL, NULL, NULL, NULL, NULL));
        assert(g.simulation.fighters[1].x_q8 == start - 832);
        assert(g.simulation.fighters[1].velocity_y_q8 == 2688);
        assert(g.combat.players[1].active == attack);
        assert(g.combat.commands[1].action == (attack ? 33u : 28u));
    }
}

/* At the same horizontal separation, 02968 accepts the threshold itself
 * and suppresses retreat when the retained distance includes extra depth. */
static void retained_retreat(void) {
    static KiGame g;
    for (int i = 0; i < 2; ++i) {
        assert(ki_game_reset_players(&g, 0, 1, 0));
        g.combat.round_ticks = 32;
        g.combat.round_loser = 0;
        g.combat.round_6229 = 1;
        int32_t distance = i ? 0xc0aa : 0xc000;
        KiCombatRawActorHooks actors = {.working_distance = &distance};
        uint8_t span[14] = {0};
        assert(ki_game_step_raw_actors(&g, bank, 0, span, NULL, NULL, NULL, NULL, NULL, NULL,
                                       &actors));
        assert(g.simulation.fighters[1].forced_direction == (i ? 0 : 1));
        assert(g.combat.vitals[1].last_input_mask == (i ? 0u : 8u));
    }
}

/* 0328C installs the exhausted first-bar reaction after 02D2C.
 * The next decision sees the full flags, then 02D2C consumes bit 5. */
static void first_bar_reaction(void) {
    static KiGame g;
    uint8_t span[14] = {0};
    for (unsigned p = 0; p < 2; ++p) {
        assert(ki_game_reset_players(&g, p ? KI_CHARACTER_SPINAL : KI_CHARACTER_EYEDOL,
                                     p ? KI_CHARACTER_EYEDOL : KI_CHARACTER_SPINAL, 0));
        g.combat.vitals[p].life_q8 = 0;
        g.combat.round_ticks = 19;
        for (unsigned t = 0; t < 2; ++t) {
            KiCombatRawActorHooks actors = {.stamp_actions = true, .frame_clock = t};
            assert(ki_game_step_raw_actors(&g, bank, t, span, NULL, NULL, NULL, NULL, NULL, NULL,
                                           &actors));
            assert(g.combat.players[p].group == 39);
            assert(g.combat.players[p].flags == (t ? 0x14 : 0x34));
        }
    }
}

int main(int argc, char **argv) {
    assert(argc >= 3);
    bank = read_file(argv[1]);
    first_bar_reaction();
    retained_retreat();
    jump_attack();
    unsigned ticks = 0;
    for (int i = 2; i < argc; ++i) {
        ticks += equivalence(argv[i]);
    }
    raw_only();
    assert(retreat_masks && span_effects);
    printf("RAW_STEP sampler_equivalent_ticks=%u full_state_equal=1 selector_masks=%u "
           "selector_span_effects=%u natural_00020180=3 cpu_release0=1 supplied_release=1 "
           "opposing_upper_bits=1 rejects=3 restore=40\n",
           ticks, retreat_masks, span_effects);
    free(bank);
    return 0;
}
