/* Raw original control/history leaf through actual KiGame owner.
 * Retained natural rows are CONDITIONED publication samples, not whole-RAM
 * history pairs, CPU execution, lifecycle or physical sampler acceptance. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8u * i));
    }
}

static void put16(uint8_t *p, uint16_t value) {
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void initialize(KiGame *game, unsigned cursor, unsigned count) {
    assert(ki_game_reset_players(game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    KiCommandHistory *history = &game->combat.input;
    for (unsigned slot = 0; slot < 2; ++slot) {
        for (unsigned i = 0; i < 256; ++i) {
            history->samples[slot][i] = 0xa5190000u ^ (slot * 0x123456u) ^ (i * 701u);
        }
        history->held[slot] = (uint16_t)(0x9669u + slot);
        history->pressed[slot] = (uint16_t)(0x5aa5u + slot);
        history->released[slot] = (uint16_t)(0x6996u + slot);
        game->combat.ai_actors[slot] = (KiActorAiState){255, 231, {17, 23, 99}};
    }
    history->cursor = cursor;
    history->count = count;
    game->combat.finish_committed = 1;
    game->combat.freeze_ticks = 19;
    game->simulation.freeze_actors = true;
    game->previous_held[0] = 0x3ff;
    game->previous_held[1] = 0x155;
    memset(&game->cpu_ai_state, 0xab, sizeof game->cpu_ai_state);
    memset(game->cpu_ai_output, 0x9a, sizeof game->cpu_ai_output);
    game->cpu_ai_globals.selection_latch[3] = 255;
}

/* Explicit expected raw words/releases avoid sharing the production decoder.
 * Whole KiGame comparison checks every other ring cell, actor, input owner,
 * freeze/finish state and canonical AI/global/output owner stays unchanged. */
static void publish(KiGame *game, const uint8_t source[14], uint32_t w0, uint32_t w1, uint16_t r0,
                    uint16_t r1) {
    KiGame expected;
    memcpy(&expected, game, sizeof expected);
    uint8_t unchanged[14];
    memcpy(unchanged, source, sizeof unchanged);
    unsigned old = game->combat.input.cursor;
    KiCommandHistory *h = &expected.combat.input;
    h->samples[0][old] = w0;
    h->samples[1][old] = w1;
    h->held[0] = (uint16_t)w0;
    h->held[1] = (uint16_t)w1;
    h->pressed[0] = (uint16_t)(w0 >> 16);
    h->pressed[1] = (uint16_t)(w1 >> 16);
    h->released[0] = r0;
    h->released[1] = r1;
    h->cursor = old == 255 ? 0 : old + 1;
    if (h->count != 256) {
        ++h->count;
    }
    ki_combat_history_publish_raw(&game->combat.input, source);
    assert(!memcmp(source, unchanged, sizeof unchanged));
    assert(!memcmp(game, &expected, sizeof expected));
}

static void exact_bits_and_cursor(void) {
    const struct {
        uint32_t a, b;
        uint16_t r0, r1;
        unsigned cursor, count;
    } cases[] = {{0xffffffffu, 0xffffffffu, 0xffff, 0xffff, 255, 255},
                 {0xffff0000u, 0x0000ffffu, 0x8000, 0x1234, 0, 256},
                 {0xa55a03c0u, 0x5aaac33cu, 0x9669, 0x6996, 71, 0}};

    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        KiGame game;
        initialize(&game, cases[i].cursor, cases[i].count);
        uint8_t guarded[18];
        memset(guarded, 0xd7, sizeof guarded);
        uint8_t *source = guarded + 2;
        put32(source, cases[i].a);
        put32(source + 4, cases[i].b);
        put16(source + 8, cases[i].r0);
        put16(source + 12, cases[i].r1);
        source[10] = 0x81;
        source[11] = 0xfe; /* Unread gap stays intact. */
        publish(&game, source, cases[i].a, cases[i].b, cases[i].r0, cases[i].r1);
        assert(guarded[0] == 0xd7 && guarded[1] == 0xd7 && guarded[16] == 0xd7 &&
               guarded[17] == 0xd7);
    }
    KiGame game;
    initialize(&game, 255, 256);
    uint8_t raw[14] = {0};
    game.combat.input.held[0] = game.combat.input.held[1] = 0;
    put32(raw, 0x00020180u);
    put32(raw + 4, 0x00020180u);
    put16(raw + 8, 0xffff);
    put16(raw + 12, 0xffff); /* Contradicts prior held, retained exactly. */
    publish(&game, raw, 0x00020180u, 0x00020180u, 0xffff, 0xffff);
    publish(&game, raw, 0x00020180u, 0x00020180u, 0xffff, 0xffff);
    assert(game.combat.input.cursor == 1 && game.combat.input.count == 256);
    assert(game.combat.input.pressed[0] == 2 && game.combat.input.pressed[1] == 2);

    /* Canonical source and destination are disjoint owners in the same KiGame. */
    initialize(&game, 17, 4);
    put32(game.cpu_ai_output, 0xa55a03c0u);
    put32(game.cpu_ai_output + 4, 0x00020180u);
    put16(game.cpu_ai_output + 8, 0x1234);
    put16(game.cpu_ai_output + 12, 0xffff);
    publish(&game, game.cpu_ai_output, 0xa55a03c0u, 0x00020180u, 0x1234, 0xffff);
}

static void retained_natural_rows(void) {
    /* pass1/natural-v3/cpu-natural.csv ticks618/619/620; physical P2 port1023.
     * Only raw word, release and next offset are conditioned here; ring hash
     * and prior full history were not captured at this instruction boundary. */
    const unsigned next_byte_offsets[] = {948, 952, 956};
    KiGame game;
    initialize(&game, 236, 236);
    game.combat.input.held[1] = 0;
    uint8_t source[14] = {0};
    put32(source + 4, 0x00020180u);
    source[10] = 0x77;
    source[11] = 0x88;
    for (unsigned i = 0; i < 3; ++i) {
        publish(&game, source, 0, 0x00020180u, 0, 0);
        assert(game.combat.input.cursor * 4u == next_byte_offsets[i]);
        assert(game.combat.input.samples[1][236 + i] == 0x00020180u);
        assert(game.combat.input.held[1] == 0x180 && game.combat.input.pressed[1] == 2);
    }
}

static void restored_suffix(void) {
    KiGame a, b, other;
    initialize(&a, 255, 255);
    initialize(&b, 0, 0);
    initialize(&other, 17, 4);
    uint8_t source[14], checkpoint[KI_GAME_STATE_CAPACITY];
    memset(source, 0x5a, sizeof source);
    put32(source, 0xffffffffu);
    put32(source + 4, 0x00020180u);
    put16(source + 8, 0x1234);
    put16(source + 12, 0xffff);
    publish(&a, source, 0xffffffffu, 0x00020180u, 0x1234, 0xffff);
    size_t size = ki_game_save(&a, checkpoint, sizeof checkpoint);
    assert(size == 94912 && ki_game_load(&b, checkpoint, size));
    uint8_t saved_b[KI_GAME_STATE_CAPACITY], x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&b, saved_b, sizeof saved_b) == size);
    for (unsigned i = 0; i < 3; ++i) {
        put32(source, 0xffff0000u + i);
        put32(source + 4, 0x00020180u);
        publish(&a, source, 0xffff0000u + i, 0x00020180u, 0x1234, 0xffff);
        assert(ki_game_save(&b, y, sizeof y) == size && !memcmp(saved_b, y, size));
        publish(&other, source, 0xffff0000u + i, 0x00020180u, 0x1234, 0xffff);
        publish(&b, source, 0xffff0000u + i, 0x00020180u, 0x1234, 0xffff);
        assert(ki_game_save(&a, x, sizeof x) == size && ki_game_save(&b, y, sizeof y) == size);
        assert(!memcmp(x, y, size));
        memcpy(saved_b, y, size);
    }
}

int main(void) {
    exact_bits_and_cursor();
    retained_natural_rows();
    restored_suffix();
    puts("RAW_HISTORY exact32_u16=1 source_gap_guards=1 both_old_cursor=1 wrap_count_cap=1 "
         "conditioned_natural_rows=3 restored_suffix=3 whole_game_canaries=1 no_activation=1");
    return 0;
}
