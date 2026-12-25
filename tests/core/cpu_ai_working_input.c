/* Inactive paired raw working-input effects through actual KiGame owners.
 * Retained finish rows are CONDITIONED source effects; caller outcomes are
 * explicit, not inferred from end-of-tick freeze. No sampler/session claim. */
#include "core/game/game.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8u * i));
    }
}

static uint32_t word(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void initialize(KiGame *game) {
    assert(ki_game_reset_players(game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    for (unsigned player = 0; player < 2; ++player) {
        for (unsigned i = 0; i < 256; ++i) {
            game->combat.input.samples[player][i] = 0xa55a0000u ^ (i * 701u) ^ (player * 0x123456u);
        }
        game->combat.input.held[player] = (uint16_t)(0xabcdu + player);
        game->combat.input.pressed[player] = (uint16_t)(0x965au + player);
        game->combat.input.released[player] = (uint16_t)(0x5aa5u + player);
        game->combat.ai_actors[player] = (KiActorAiState){255, 231, {17, 23, 99}};
    }
    game->combat.input.cursor = 255;
    game->combat.input.count = 256;
    game->previous_held[0] = 0x3ff;
    game->previous_held[1] = 0x155;
    game->combat.freeze_ticks = 19;
    game->combat.finish_committed = 1;
    memset(&game->cpu_ai_state, 0xab, sizeof game->cpu_ai_state);
    memset(game->cpu_ai_output, 0x9a, sizeof game->cpu_ai_output);
    /* Source bytes14/15 are unowned. Guard them through the surrounding native
     * object, never by indexing beyond the declared14-byte array. */
    _Static_assert(offsetof(KiGame, cpu_ai_globals) >= offsetof(KiGame, cpu_ai_output) + 16,
                   "two surrounding object guard bytes available");
    unsigned char *object = (unsigned char *)game;
    object[offsetof(KiGame, cpu_ai_output) + 14] = 0xd7;
    object[offsetof(KiGame, cpu_ai_output) + 15] = 0xe8;
    put32(game->cpu_ai_output, 0xfedc0180u);
    put32(game->cpu_ai_output + 4, 0xa55a0300u);
    game->cpu_ai_output[8] = 0x12;
    game->cpu_ai_output[9] = 0x34;
    game->cpu_ai_output[10] = 0x56;
    game->cpu_ai_output[11] = 0x78;
    game->cpu_ai_output[12] = 0x9a;
    game->cpu_ai_output[13] = 0xbc;
}

static void expect_word(KiGame *game, unsigned player, uint32_t value) {
    put32(game->cpu_ai_output + player * 4, value);
    game->combat.input.held[player] = (uint16_t)value;
    game->combat.input.pressed[player] = (uint16_t)(value >> 16);
}

static uint32_t begin(KiGame *game, unsigned player, bool replace, uint32_t replacement) {
    KiGame expected;
    memcpy(&expected, game, sizeof expected);
    uint32_t saved = word(game->cpu_ai_output + player * 4);
    if (replace) {
        expect_word(&expected, player, replacement);
        if (!replacement) {
            unsigned bytes = player ? 2 : 4;
            memset(expected.cpu_ai_output + 8 + player * 4, 0, bytes);
            expected.combat.input.released[player] = 0;
        }
    }
    uint32_t actual = ki_combat_input_begin_raw(&game->combat.input, game->cpu_ai_output, player,
                                                replace, replacement);
    assert(actual == saved && !memcmp(game, &expected, sizeof expected));
    return actual;
}

static void restore(KiGame *game, unsigned player, uint32_t saved) {
    KiGame expected;
    memcpy(&expected, game, sizeof expected);
    expect_word(&expected, player, saved);
    ki_combat_input_restore_raw(&game->combat.input, game->cpu_ai_output, player, saved);
    assert(!memcmp(game, &expected, sizeof expected));
}

static void paired_boundaries(void) {
    const uint32_t replacements[] = {0, 0x100, 0x200, 0xffffffffu, 0xffff0000u};
    for (unsigned player = 0; player < 2; ++player) {
        KiGame untouched;
        initialize(&untouched);
        (void)begin(&untouched, player, false, 0); /* Full no-replace no-mutation. */
        (void)begin(&untouched, player, false, 0xffffffffu);
        for (unsigned i = 0; i < sizeof replacements / sizeof replacements[0]; ++i) {
            KiGame game;
            initialize(&game);
            uint32_t saved = begin(&game, player, true, replacements[i]);
            restore(&game, player, saved);
            assert(game.combat.input.cursor == 255 && game.combat.input.count == 256);
            if (!replacements[i]) {
                assert(!game.combat.input.released[player]);
            }
        }
        /* Saving zero then restoring it is not a suppression operation: the
         * nonzero raw release/gap and working release must survive restore0. */
        KiGame game;
        initialize(&game);
        expect_word(&game, player, 0);
        uint32_t saved = begin(&game, player, true, 0x00020180u);
        assert(saved == 0);
        restore(&game, player, saved);
        assert(game.combat.input.released[player] == (uint16_t)(0x5aa5u + player));
        assert(game.cpu_ai_output[8] == 0x12 && game.cpu_ai_output[9] == 0x34 &&
               game.cpu_ai_output[10] == 0x56 && game.cpu_ai_output[11] == 0x78 &&
               game.cpu_ai_output[12] == 0x9a && game.cpu_ai_output[13] == 0xbc);
    }
}

static void retained_finish_effects(void) {
    /* Existing controlled-health p2-bar1-finish ticks207/208/209:
     * saved1/1/10001, working1/0/10001, history1/1/10001.
     * Explicit actor-entry outcomes select restore/skip/restore; sampled
     * endtick freeze1/0/0 is deliberately not the branch predicate. */
    const uint32_t saved_words[] = {1, 1, 0x10001};
    const uint32_t working_words[] = {1, 0, 0x10001};
    const bool restore_normal_exit[] = {true, false, true};
    const unsigned offsets[] = {692, 696, 700};
    KiGame game;
    initialize(&game);
    game.combat.input.cursor = 172;
    game.combat.input.count = 172;
    memset(game.cpu_ai_output, 0, sizeof game.cpu_ai_output);
    for (unsigned i = 0; i < 3; ++i) {
        put32(game.cpu_ai_output + 4, saved_words[i]);
        ki_combat_history_publish_raw(&game.combat.input, game.cpu_ai_output);
        unsigned latest = (game.combat.input.cursor + 255) & 255;
        assert(game.combat.input.samples[1][latest] == saved_words[i]);
        uint32_t saved = begin(&game, 1, true, 0);
        assert(saved == saved_words[i]);
        if (restore_normal_exit[i]) {
            restore(&game, 1, saved);
        }
        assert(word(game.cpu_ai_output + 4) == working_words[i]);
        assert(game.combat.input.samples[1][latest] == saved_words[i]);
        assert(game.combat.input.cursor * 4 == offsets[i]);
    }
}

static void restored_paired_suffix(void) {
    KiGame a, b, other;
    initialize(&a);
    initialize(&b);
    initialize(&other);
    uint32_t initial = begin(&a, 0, true, 0);
    restore(&a, 0, initial);
    uint8_t checkpoint[KI_GAME_STATE_CAPACITY], x[KI_GAME_STATE_CAPACITY],
        y[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(&a, checkpoint, sizeof checkpoint);
    assert(size == 94912 && ki_game_load(&b, checkpoint, size));
    /* Checkpoint is between completed pairs; tokens are caller-local and no
     * claim is made that a mid-pair851c token was serialized by KiGame. */
    for (unsigned player = 0; player < 2; ++player) {
        assert(ki_game_save(&b, y, sizeof y) == size);
        uint32_t saved_a = begin(&a, player, true, 0xffffffffu);
        restore(&a, player, saved_a);
        assert(ki_game_save(&b, x, sizeof x) == size && !memcmp(x, y, size));
        uint32_t saved_other = begin(&other, 1 - player, true, 0);
        restore(&other, 1 - player, saved_other);
        uint32_t saved_b = begin(&b, player, true, 0xffffffffu);
        assert(saved_a == saved_b);
        restore(&b, player, saved_b);
        assert(ki_game_save(&a, x, sizeof x) == size && ki_game_save(&b, y, sizeof y) == size);
        assert(!memcmp(x, y, size));
    }
}

int main(void) {
    paired_boundaries();
    retained_finish_effects();
    restored_paired_suffix();
    puts("RAW_WORKING full32_saved_restore=1 no_replace_exact=1 aux_projection4_2=1 "
         "restore0_retains_release=1 whole_game_canaries=1 conditioned_finish_rows=3 "
         "explicit_restore_outcomes=1 restored_suffix=2 no_activation=1");
    return 0;
}
