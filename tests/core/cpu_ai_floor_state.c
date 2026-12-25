/* Canonical actor+9E ownership/checkpoint tests. Raw seeds are native codec
 * conditioning, not arcade execution. CLI: effects-bank input v64-state-stream.
 * The root floor-phase regression separately proves source update semantics. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { STATE_BYTES = 94912, PRIOR_BYTES = 94536, OWNER_OFFSET = PRIOR_BYTES };

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8 * i));
    }
}

static uint32_t digest(const uint8_t *data, size_t size) {
    uint32_t hash = 2166136261u;
    for (size_t i = 16; i < size; ++i) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    return hash;
}

static void repair(uint8_t *data, size_t size) {
    put32(data + 12, digest(data, size));
}

static void same_game(const KiGame *a, const KiGame *b) {
    uint8_t x[STATE_BYTES], y[STATE_BYTES];
    assert(ki_game_save(a, x, sizeof x) == sizeof x);
    assert(ki_game_save(b, y, sizeof y) == sizeof y);
    assert(memcmp(x, y, sizeof x) == 0);
}

static void rejected(KiGame *game, const uint8_t *data, size_t size) {
    KiGame before;
    memcpy(&before, game, sizeof before);
    assert(!ki_game_load(game, data, size));
    assert(memcmp(game, &before, sizeof before) == 0);
}

static void codec(void) {
    KiGame game, restored, unrelated;
    assert(ki_game_reset_players(&game, 0, 1, 0));
    assert(ki_game_reset_players(&unrelated, 1, 0, 3));
    unrelated.combat.floor_refresh[0] = 0x3456;
    unrelated.combat.floor_refresh[1] = 0xabcd;
    KiGame untouched = unrelated;
    uint8_t data[STATE_BYTES], bad[STATE_BYTES], saved[STATE_BYTES];
    assert(ki_game_save(&game, NULL, 0) == STATE_BYTES);
    static const uint16_t values[] = {0, 1, 20, 0x7fff, 0x8000, 0xffff};
    for (unsigned a = 0; a < sizeof values / sizeof values[0]; ++a) {
        for (unsigned b = 0; b < sizeof values / sizeof values[0]; ++b) {
            game.combat.floor_refresh[0] = values[a];
            game.combat.floor_refresh[1] = values[b];
            KiGame before = game;
            assert(ki_game_save(&game, data, sizeof data) == sizeof data);
            assert(le32(data) == 0x5347494b && le32(data + 4) == CHECKPOINT_VERSION);
            assert(le32(data + 8) == STATE_BYTES && le32(data + 12) == digest(data, sizeof data));
            assert(le32(data + OWNER_OFFSET) == ((uint32_t)values[a] | (uint32_t)values[b] << 16));
            same_game(&game, &before);
            assert(ki_game_load(&restored, data, sizeof data));
            assert(restored.combat.floor_refresh[0] == values[a]);
            assert(restored.combat.floor_refresh[1] == values[b]);
            same_game(&game, &restored);
            same_game(&unrelated, &untouched);
        }
    }
    /* Each appended byte is independent. There are no invalid raw halfwords:
     * 0x8000..FFFF must survive instead of signed/clamped or timer validation. */
    static const uint8_t bytes[] = {0, 1, 0x7f, 0x80, 0xff};
    for (unsigned i = 0; i < 4; ++i) {
        for (unsigned j = 0; j < sizeof bytes; ++j) {
            memcpy(bad, data, sizeof bad);
            put32(bad + OWNER_OFFSET, 0xa5b6c7d8u);
            bad[OWNER_OFFSET + i] = bytes[j];
            repair(bad, sizeof bad);
            assert(ki_game_load(&restored, bad, sizeof bad));
            uint32_t packed = le32(bad + OWNER_OFFSET);
            assert(restored.combat.floor_refresh[0] == (uint16_t)packed);
            assert(restored.combat.floor_refresh[1] == (uint16_t)(packed >> 16));
            assert(ki_game_save(&restored, saved, sizeof saved) == sizeof saved);
            assert(memcmp(saved, bad, sizeof saved) == 0);
        }
    }
    memset(bad, 0xa5, sizeof bad);
    assert(ki_game_save(&game, bad, sizeof bad - 1) == 0);
    for (size_t i = 0; i < sizeof bad; ++i) {
        assert(bad[i] == 0xa5);
    }
    rejected(&restored, NULL, sizeof data);
    rejected(&restored, data, sizeof data - 1);
    memcpy(bad, data, sizeof bad);
    put32(bad + 4, 64);
    rejected(&restored, bad, sizeof bad);
    memcpy(bad, data, sizeof bad);
    put32(bad + 8, PRIOR_BYTES);
    rejected(&restored, bad, sizeof bad);
    memcpy(bad, data, sizeof bad);
    bad[OWNER_OFFSET] ^= 1;
    rejected(&restored, bad, sizeof bad);
    /* A malformed old narrow owner must reject even after all new raw bytes
     * decoded successfully; destination transactionality includes padding. */
    memcpy(bad, data, sizeof bad);
    put32(bad + PRIOR_BYTES - 4, 256);
    repair(bad, sizeof bad);
    rejected(&restored, bad, sizeof bad);
    for (unsigned mask = 0; mask < 4; ++mask) {
        assert(ki_game_reset_players(&restored, mask & 1, (mask + 1) & 1, mask));
        assert(restored.combat.floor_refresh[0] == 0);
        assert(restored.combat.floor_refresh[1] == 0);
        same_game(&unrelated, &untouched);
    }
    ki_game_reset(&restored);
    assert(restored.combat.floor_refresh[0] == 0 && restored.combat.floor_refresh[1] == 0);
}

static unsigned retained_prefix(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file);
    uint8_t old[PRIOR_BYTES], current[STATE_BYTES], saved[STATE_BYTES];
    KiGame decoded;
    assert(ki_game_reset_players(&decoded, 0, 1, 0));
    unsigned count = 0;
    for (;;) {
        size_t n = fread(old, 1, sizeof old, file);
        if (!n) {
            break;
        }
        assert(n == sizeof old);
        assert(le32(old) == 0x5347494b && le32(old + 4) == 64 && le32(old + 8) == PRIOR_BYTES);
        assert(le32(old + 12) == digest(old, sizeof old));
        rejected(&decoded, old, sizeof old);
        /* Deliberately adapt a retained v64 fixture, not backward-load it.
         * All 94,520 prior payload bytes must pass through the actual codec. */
        memset(current, 0, sizeof current);
        memcpy(current, old, sizeof old);
        put32(current + 4, CHECKPOINT_VERSION);
        put32(current + 8, STATE_BYTES);
        put32(current + OWNER_OFFSET, 0x8000ffffu ^ count);
        repair(current, sizeof current);
        assert(ki_game_load(&decoded, current, sizeof current));
        assert(ki_game_save(&decoded, saved, sizeof saved) == sizeof saved);
        assert(memcmp(saved + 16, old + 16, PRIOR_BYTES - 16) == 0);
        assert(memcmp(saved, current, sizeof saved) == 0);
        ++count;
    }
    assert(!ferror(file) && fclose(file) == 0 && count > 0);
    return count;
}

static unsigned replay(const uint8_t *bank, const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    KiGame game, resumed, unrelated;
    assert(ki_game_reset_players(&game, 0, 1, 0));
    assert(ki_game_reset_players(&unrelated, 1, 0, 0));
    game.combat.floor_refresh[0] = 0x8000;
    game.combat.floor_refresh[1] = 0xffff;
    unrelated.combat.floor_refresh[0] = 0x1234;
    unrelated.combat.floor_refresh[1] = 0x5678;
    uint8_t data[STATE_BYTES];
    assert(ki_game_save(&game, data, sizeof data) == sizeof data);
    assert(ki_game_load(&resumed, data, sizeof data));
    unsigned tick = 0, held[2], restores = 1;
    while (fscanf(file, "%u %u", held, held + 1) == 2) {
        if (tick == 32 || tick == 58 || tick == 83) {
            assert(ki_game_save(&game, data, sizeof data) == sizeof data);
            assert(ki_game_load(&resumed, data, sizeof data));
            ++restores;
        }
        KiTickInput input = {.tick = tick, .held = {(uint16_t)held[0], (uint16_t)held[1]}};
        assert(ki_game_step(&game, bank, &input));
        /* A different match may mutate its own owner or reset independently. */
        KiTickInput noise = {.tick = unrelated.simulation.tick, .held = {0, 0}};
        assert(ki_game_step(&unrelated, bank, &noise));
        if (tick == 57) {
            assert(ki_game_reset_players(&unrelated, 1, 0, 0));
        }
        assert(ki_game_step(&resumed, bank, &input));
        same_game(&game, &resumed);
        ++tick;
    }
    assert(!ferror(file) && fclose(file) == 0 && tick == 100 && restores == 4);
    return tick;
}

int main(int argc, char **argv) {
    assert(argc == 4);
    codec();
    unsigned states = retained_prefix(argv[3]);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank);
    assert(fread(bank, 1, KI_FX_BYTES, file) == KI_FX_BYTES && fclose(file) == 0);
    unsigned ticks = replay(bank, argv[2]);
    free(bank);
    printf("floor9E owner: raw16 both slots/4 wire bytes, zero construction, transactional invalid "
           "loads, "
           "%u interleaved unreseeded restored ticks, %u retained v64 payload roundtrips passed\n",
           ticks, states);
    return 0;
}
