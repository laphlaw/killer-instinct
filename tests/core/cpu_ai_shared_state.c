/* Actual KiGame raw AI owners and append-only current codec (v60 retains v59 owners).
 * CLI: effects-bank 100-row-history-freeze-input accepted-v58-101-state-stream.
 * Nonzero seeds are conditioned native storage tests; no original AI runs.
 * Native constructor zeroes are not original bout/reset acceptance. */
#include "checkpoint_version.h"
#include "flat_axis_payload.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    LEGACY_BYTES = 84952,
    STATE_BYTES = 94912,
    RAW_STATE_BYTES = 2368,
    OUTPUT_OFFSET = 94424,
    RAW_BYTES = 2382,
    TICKS = 100,
    GAMEPLAY_OFFSET = 94516 /* v61+ 8521/84f8/6224/84fc/6229: gameplay-produced owners. */
};

_Static_assert(sizeof(KiCpuAiState) == RAW_STATE_BYTES, "canonical original span");
_Static_assert(STATE_BYTES <= KI_GAME_STATE_CAPACITY, "codec capacity");

static uint32_t le32(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8u * i));
    }
}

static uint32_t digest(const uint8_t *p, size_t size) {
    uint32_t value = 2166136261u;
    for (size_t i = 0; i < size; ++i) {
        value = (value ^ p[i]) * 16777619u;
    }
    return value;
}

static void repair_digest(uint8_t *data) {
    put32(data + 12, digest(data + 16, STATE_BYTES - 16));
}

static uint8_t pattern(unsigned i, unsigned salt) {
    /* Adjacent positions differ; all raw values, including0/255, occur. */
    return (uint8_t)(i * 73u + (i >> 8) * 19u + salt);
}

static void seed(KiGame *game, unsigned salt) {
    unsigned char *state = (unsigned char *)&game->cpu_ai_state;
    for (unsigned i = 0; i < RAW_STATE_BYTES; ++i) {
        state[i] = pattern(i, salt);
    }
    for (unsigned i = 0; i < 14; ++i) {
        game->cpu_ai_output[i] = pattern(RAW_STATE_BYTES + i, salt);
    }
    game->cpu_ai_output[0] = 0;
    game->cpu_ai_output[13] = 255;
}

static void owners_equal(const KiGame *a, const KiGame *b) {
    assert(!memcmp(&a->cpu_ai_state, &b->cpu_ai_state, sizeof(a->cpu_ai_state)));
    assert(!memcmp(a->cpu_ai_output, b->cpu_ai_output, sizeof(a->cpu_ai_output)));
}

static void owners_zero(const KiGame *game) {
    const unsigned char *state = (const unsigned char *)&game->cpu_ai_state;
    for (unsigned i = 0; i < RAW_STATE_BYTES; ++i) {
        assert(state[i] == 0);
    }
    for (unsigned i = 0; i < 14; ++i) {
        assert(game->cpu_ai_output[i] == 0);
    }
}

static void wire_exact(const KiGame *game, const uint8_t *wire) {
    assert(le32(wire) == 0x5347494bu && le32(wire + 4) == CHECKPOINT_VERSION);
    assert(le32(wire + 8) == STATE_BYTES);
    assert(le32(wire + 12) == digest(wire + 16, STATE_BYTES - 16));
    const unsigned char *state = (const unsigned char *)&game->cpu_ai_state;
    for (unsigned i = 0; i < RAW_STATE_BYTES; ++i) {
        assert(le32(wire + LEGACY_BYTES + i * 4u) == state[i]);
    }
    for (unsigned i = 0; i < 14; ++i) {
        assert(le32(wire + OUTPUT_OFFSET + i * 4u) == game->cpu_ai_output[i]);
    }
}

static void same_game(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(a, x, sizeof(x)) == STATE_BYTES);
    assert(ki_game_save(b, y, sizeof(y)) == STATE_BYTES);
    assert(!memcmp(x, y, STATE_BYTES));
}

static void rejected(KiGame *game, const uint8_t *wire, size_t size) {
    unsigned char before[sizeof(KiGame)];
    memcpy(before, game, sizeof(before));
    assert(!ki_game_load(game, wire, size));
    /* Includes host padding: an incomplete decode cannot mutate the owner. */
    assert(!memcmp(before, game, sizeof(before)));
}

static void read_legacy(FILE *file, uint8_t *wire) {
    assert(fread(wire, 1, LEGACY_BYTES, file) == LEGACY_BYTES);
    assert(le32(wire) == 0x5347494bu && le32(wire + 4) == 58);
    assert(le32(wire + 8) == LEGACY_BYTES);
    assert(le32(wire + 12) == digest(wire + 16, LEGACY_BYTES - 16));
}

/* Historical v58 predates the accepted successful type21 full-clear repair.
 * At native tick59 PC642 reads bank0,20: source04574->0457C->045AC->054D0.
 * Admit only this exact old slot2 snapshot, never arbitrary inactive residues. */
static void historical_terminal_clear(uint8_t *prior, const uint8_t *current, unsigned tick) {
    if (tick < 60) {
        return;
    }
    assert(tick <= 100);
    static const uint32_t old_slot2[59] = {
        [0] = 79614, [1] = 25088, [2] = 68608, [5] = 13373804, [6] = 7446892, [7] = 4345, [8] = 256,
        [13] = 642,  [14] = 6,    [15] = 11,   [17] = 3,       [19] = 1,      [27] = 1,   [30] = 4};
    for (unsigned i = 0; i < 59; ++i) {
        assert(le32(prior + 33040 + 4 * i) == old_slot2[i]);
        assert(le32(current + 33040 + 4 * i) == 0);
    }
    memset(prior + 33040, 0, sizeof old_slot2); /* Local comparison copy only. */
}

static void aliases(KiGame *game) {
    unsigned char *raw = (unsigned char *)&game->cpu_ai_state;
    assert(raw + 0x38 == game->cpu_ai_state.records[1].bytes + 0x18);
    assert(raw + 0x248 == game->cpu_ai_state.reserved + 8);
    assert(raw + 0x25c == game->cpu_ai_state.selector.bytes + 0x0c);
    assert(raw + 0x8c0 == game->cpu_ai_state.hints.chance);
    assert(raw + 0x900 == game->cpu_ai_state.hints.delay);
    /* Slot1's source ten-byte view overlaps slot0's raw output view. */
    uint8_t *slot0 = game->cpu_ai_output, *slot1 = game->cpu_ai_output + 4;
    assert(slot0 + 8 == slot1 + 4 && slot1 + 9 == game->cpu_ai_output + 13);
}

static void persistence_and_construction(FILE *legacy) {
    KiGame owned, restored, unrelated;
    assert(ki_game_reset_players(&owned, 0, 1, 0));
    owners_zero(&owned);
    assert(ki_game_reset_players(&unrelated, 1, 0, 0));
    seed(&owned, 53);
    seed(&unrelated, 91);
    aliases(&owned);
    KiGame untouched = unrelated;
    uint8_t wire[KI_GAME_STATE_CAPACITY], bad[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(NULL, NULL, 0) == STATE_BYTES);
    assert(ki_game_save(&owned, wire, sizeof(wire)) == STATE_BYTES);
    wire_exact(&owned, wire);
    memset(&restored, 0xa5, sizeof(restored));
    assert(ki_game_load(&restored, wire, STATE_BYTES));
    owners_equal(&owned, &restored);
    aliases(&restored);
    same_game(&owned, &restored);
    same_game(&unrelated, &untouched);

    /* Representative decoder boundaries only: all2382 wire positions were
     * checked above; repeating the common U8 rejection for each adds no rule. */
    const unsigned positions[] = {0,     0x3f,  0x248,           0x250,
                                  0x8c0, 0x93f, RAW_STATE_BYTES, RAW_BYTES - 1};
    for (unsigned i = 0; i < sizeof(positions) / sizeof(positions[0]); ++i) {
        size_t at = LEGACY_BYTES + (size_t)positions[i] * 4u;
        memcpy(bad, wire, STATE_BYTES);
        put32(bad + at, 255);
        repair_digest(bad);
        assert(ki_game_load(&restored, bad, STATE_BYTES));
        uint8_t saved[KI_GAME_STATE_CAPACITY];
        assert(ki_game_save(&restored, saved, sizeof(saved)) == STATE_BYTES);
        assert(!memcmp(saved, bad, STATE_BYTES));
        put32(bad + at, 256);
        repair_digest(bad);
        rejected(&restored, bad, STATE_BYTES);
    }
    /* Raw byte domains do not imply that their embedded pointers, opcodes or
     * output masks are executable. Every byte255 must still round-trip. */
    memset(&owned.cpu_ai_state, 255, sizeof(owned.cpu_ai_state));
    memset(owned.cpu_ai_output, 255, sizeof(owned.cpu_ai_output));
    assert(ki_game_save(&owned, bad, sizeof(bad)) == STATE_BYTES);
    assert(ki_game_load(&restored, bad, STATE_BYTES));
    owners_equal(&owned, &restored);
    same_game(&owned, &restored);

    read_legacy(legacy, bad);
    rejected(&restored, bad, LEGACY_BYTES);
    assert(!fseek(legacy, 0, SEEK_SET));
    /* The payload keeps a valid digest, so only the version can reject these:
     * 58 is the recorded ancestor, 71 has the old pair-axis meaning, 73 and 74
     * belong to timeout and retry matches, and 75 does not exist. */
    const uint32_t other_versions[] = {58, CHECKPOINT_VERSION - 1, CHECKPOINT_VERSION + 1,
                                       CHECKPOINT_VERSION + 2, CHECKPOINT_VERSION + 3};
    for (size_t i = 0; i < sizeof(other_versions) / sizeof(*other_versions); ++i) {
        memcpy(bad, wire, STATE_BYTES);
        put32(bad + 4, other_versions[i]);
        rejected(&restored, bad, STATE_BYTES);
    }
    memcpy(bad, wire, STATE_BYTES);
    put32(bad + 8, STATE_BYTES - 4);
    rejected(&restored, bad, STATE_BYTES);
    rejected(&restored, wire, STATE_BYTES - 1);
    memcpy(bad, wire, STATE_BYTES);
    bad[12] ^= 1;
    rejected(&restored, bad, STATE_BYTES);
    memset(bad, 0xa5, sizeof(bad));
    assert(!ki_game_save(&owned, bad, STATE_BYTES - 1));
    for (size_t i = 0; i < sizeof(bad); ++i) {
        assert(bad[i] == 0xa5);
    }

    for (unsigned mask = 0; mask < 4; ++mask) {
        seed(&restored, 71);
        assert(ki_game_reset_players(&restored, 0, 1, mask));
        owners_zero(&restored);
        same_game(&unrelated, &untouched);
    }
    seed(&restored, 71);
    ki_game_reset(&restored);
    owners_zero(&restored);
    printf("SHARED_CODEC raw_bytes=%u wire_positions=%u range_rejects=8 "
           "version=%u bytes=%u native_construction_only=1\n",
           RAW_BYTES, RAW_BYTES, CHECKPOINT_VERSION, STATE_BYTES);
}

static void replay(const uint8_t *bank, FILE *input, FILE *legacy) {
    KiGame owned, plain, resumed, unrelated;
    assert(ki_game_reset_players(&owned, 0, 1, 0));
    assert(ki_game_reset_players(&plain, 0, 1, 0));
    assert(ki_game_reset_players(&unrelated, 1, 0, 0));
    seed(&owned, 53);
    seed(&unrelated, 91);
    KiGame expected_owner = owned, expected_unrelated = unrelated;
    uint8_t current[KI_GAME_STATE_CAPACITY], ordinary[KI_GAME_STATE_CAPACITY];
    uint8_t prior[LEGACY_BYTES];
    unsigned restores = 0, frozen_ticks = 0;
    for (unsigned tick = 0; tick <= TICKS; ++tick) {
        assert(ki_game_save(&owned, current, sizeof(current)) == STATE_BYTES);
        assert(ki_game_save(&plain, ordinary, sizeof(ordinary)) == STATE_BYTES);
        wire_exact(&owned, current);
        owners_equal(&owned, &expected_owner);
        owners_equal(&unrelated, &expected_unrelated);
        owners_zero(&plain);
        /* Inert arbitrary raw owners cannot affect any preexisting gameplay. */
        assert(!memcmp(current + 16, ordinary + 16, LEGACY_BYTES - 16));
        read_legacy(legacy, prior);
        historical_terminal_clear(prior, ordinary, tick);
        flat_axis_publication(prior, ordinary, tick);
        assert(!memcmp(prior + 16, ordinary + 16, LEGACY_BYTES - 16));
        if (tick == 59) {
            const KiEffect *effect = &plain.effects.actors[2];
            assert(effect->type == 21 && effect->pc == 642 && effect->timer == 0 &&
                   !plain.effects.errors);
            assert(bank[KI_FX_SCRIPTS + 642] == 0 && bank[KI_FX_SCRIPTS + 643] == 20);
        }
        for (size_t i = LEGACY_BYTES; i < GAMEPLAY_OFFSET; ++i) {
            assert(ordinary[i] == 0);
        }
        /* Later owners are gameplay state (seeded9f10 also gates the clock);
         * their own tests cover them. */
        if (tick == 0 || tick == 32 || tick == 58 || tick == 83) {
            assert(ki_game_load(&resumed, current, STATE_BYTES));
            ++restores;
        }
        same_game(&owned, &resumed);
        if (tick == TICKS) {
            break;
        }
        unsigned left, right;
        assert(fscanf(input, "%u %u", &left, &right) == 2);
        assert(left <= 1023 && right <= 1023);
        KiTickInput controls = {.tick = tick, .held = {(uint16_t)left, (uint16_t)right}};
        KiTickInput noise = {.tick = tick, .held = {0, 0}};
        assert(ki_game_step(&owned, bank, &controls));
        assert(ki_game_step(&unrelated, bank, &noise));
        assert(ki_game_step(&resumed, bank, &controls));
        assert(ki_game_step(&plain, bank, &controls));
        if (owned.simulation.freeze_actors) {
            ++frozen_ticks;
        }
    }
    unsigned left, right;
    assert(fscanf(input, "%u %u", &left, &right) == EOF && !ferror(input));
    assert(fgetc(legacy) == EOF && !ferror(legacy));
    assert(restores == 4 && frozen_ticks > 0);
    printf("SHARED_REPLAY ticks=100 states=101 restores=%u frozen_ticks=%u "
           "legacy_v58_payload_bytes=8578536 exact_terminal_clear_delta_words=574 "
           "inert_seeded_owners=1 "
           "interleaved_game=1 original_ai_inactive=1\n",
           restores, frozen_ticks);
}

int main(int argc, char **argv) {
    assert(argc == 4);
    FILE *legacy = fopen(argv[3], "rb");
    assert(legacy);
    persistence_and_construction(legacy);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank);
    assert(fread(bank, 1, KI_FX_BYTES, file) == KI_FX_BYTES);
    assert(fgetc(file) == EOF && !ferror(file) && !fclose(file));
    FILE *input = fopen(argv[2], "r");
    assert(input);
    replay(bank, input, legacy);
    assert(!fclose(input) && !fclose(legacy));
    free(bank);
    puts("SHARED_STATE_RESULT actual_owner_codec=passed "
         "lifecycle_globals_rng_activation=not_implemented");
    return 0;
}
