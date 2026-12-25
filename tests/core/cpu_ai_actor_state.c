/* Actual native actor-byte ownership, codec and admitted-contact regression.
 * CLI: effects-bank existing-input legacy-v56-stream legacy-v57-stream.
 * No original AI runs.
 * Nonzero owner seeds condition these native tests; they are not arcade captures. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    STATE_BYTES = 94912,
    OWNER_OFFSET = 19640,
    LEGACY_STATE_BYTES = 84904,
    PRIOR_STATE_BYTES = 84944
};

static uint32_t le32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void put32(uint8_t *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        p[i] = (uint8_t)(value >> (8 * i));
    }
}

static void repair_digest(uint8_t *data, size_t size) {
    uint32_t hash = 2166136261u;
    for (size_t i = 16; i < size; ++i) {
        hash = (hash ^ data[i]) * 16777619u;
    }
    put32(data + 12, hash);
}

static KiActorAiState seed(unsigned player) {
    return (KiActorAiState){
        (uint8_t)(17 + player),
        (uint8_t)(33 + player),
        {(uint8_t)(65 + player), (uint8_t)(129 + player), (uint8_t)(254 + player)}};
}

static void same_owner(const KiActorAiState *a, const KiActorAiState *b) {
    assert(a->history_cursor == b->history_cursor);
    assert(a->reserved_d5 == b->reserved_d5);
    assert(a->hint.category == b->hint.category);
    assert(a->hint.delay == b->hint.delay);
    assert(a->hint.cooldown == b->hint.cooldown);
}

static void same_game(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == STATE_BYTES && ki_game_save(b, y, sizeof y) == n);
    assert(memcmp(x, y, n) == 0);
}

static void rejected(KiGame *destination, const uint8_t *data, size_t size) {
    KiGame before;
    memcpy(&before, destination, sizeof before);
    assert(!ki_game_load(destination, data, size));
    /* Destination transactionality includes native padding, not merely fields
     * that could accidentally be omitted from both saves. */
    assert(memcmp(destination, &before, sizeof before) == 0);
}

static void persistence(const char *legacy_path, const char *prior_path) {
    KiGame owned, restored;
    assert(ki_game_reset_players(&owned, 0, 1, 0));
    for (unsigned p = 0; p < 2; ++p) {
        owned.combat.ai_actors[p] = seed(p);
    }
    uint8_t data[KI_GAME_STATE_CAPACITY], bad[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(&owned, data, sizeof data);
    assert(size == STATE_BYTES && le32(data + 4) == CHECKPOINT_VERSION);
    const uint8_t expected[10] = {17, 33, 65, 129, 254, 18, 34, 66, 130, 255};
    for (unsigned i = 0; i < 10; ++i) {
        assert(le32(data + OWNER_OFFSET + i * 4) == expected[i]);
    }
    assert(ki_game_load(&restored, data, size));
    for (unsigned p = 0; p < 2; ++p) {
        same_owner(&owned.combat.ai_actors[p], &restored.combat.ai_actors[p]);
    }
    same_game(&owned, &restored);

    /* +27 is a raw retained actor byte, even though opcode8 publishes 0/1.
     * Locate each actual wire owner by changing only that byte; skip digest. */
    for (unsigned p = 0; p < 2; ++p) {
        owned.combat.guards[p].source_air = 255;
        assert(ki_game_save(&owned, bad, sizeof bad) == size);
        size_t offset = 0;
        unsigned changed = 0;
        for (size_t i = 16; i < size; ++i) {
            if (data[i] != bad[i]) {
                offset = i;
                ++changed;
            }
        }
        assert(changed == 1 && !(offset & 3) && le32(bad + offset) == 255);
        assert(ki_game_load(&restored, bad, size));
        assert(restored.combat.guards[p].source_air == 255);
        same_game(&owned, &restored);
        put32(bad + offset, 256);
        repair_digest(bad, size);
        rejected(&restored, bad, size);
        owned.combat.guards[p].source_air = 0;
    }

    /* Every byte has an independent wire position and accepts full raw255.
     * D4 is masked only by its eventual source producer, not by the loader. */
    for (unsigned i = 0; i < 10; ++i) {
        memcpy(bad, data, size);
        put32(bad + OWNER_OFFSET + i * 4, 255);
        repair_digest(bad, size);
        assert(ki_game_load(&restored, bad, size));
        assert(ki_game_hash(&owned) != ki_game_hash(&restored) || expected[i] == 255);
        uint8_t saved[KI_GAME_STATE_CAPACITY];
        assert(ki_game_save(&restored, saved, sizeof saved) == size);
        assert(memcmp(bad, saved, size) == 0);
        put32(bad + OWNER_OFFSET + i * 4, 256);
        repair_digest(bad, size);
        rejected(&restored, bad, size);
    }
    for (unsigned p = 0; p < 2; ++p) {
        owned.combat.ai_actors[p] = (KiActorAiState){255, 255, {255, 255, 255}};
    }
    assert(ki_game_save(&owned, data, sizeof data) == size);
    assert(ki_game_load(&restored, data, size));
    for (unsigned p = 0; p < 2; ++p) {
        same_owner(&owned.combat.ai_actors[p], &restored.combat.ai_actors[p]);
    }

    memset(bad, 0xa5, sizeof bad);
    assert(ki_game_save(&owned, bad, size - 1) == 0);
    for (size_t i = 0; i < sizeof bad; ++i) {
        assert(bad[i] == 0xa5);
    }
    rejected(&restored, data, size - 1);
    memcpy(bad, data, size);
    put32(bad + 4, 56);
    rejected(&restored, bad, size);
    FILE *legacy = fopen(legacy_path, "rb");
    assert(legacy);
    assert(fread(bad, 1, LEGACY_STATE_BYTES, legacy) == LEGACY_STATE_BYTES);
    assert(fclose(legacy) == 0 && le32(bad + 4) == 56);
    rejected(&restored, bad, LEGACY_STATE_BYTES);
    FILE *prior = fopen(prior_path, "rb");
    assert(prior);
    assert(fread(bad, 1, PRIOR_STATE_BYTES, prior) == PRIOR_STATE_BYTES);
    assert(fclose(prior) == 0 && le32(bad + 4) == 57);
    rejected(&restored, bad, PRIOR_STATE_BYTES);

    /* A reset of one match cannot clear the other match's retained bytes. */
    for (unsigned p = 0; p < 2; ++p) {
        owned.combat.guards[p].source_air = 255;
    }
    for (unsigned mask = 0; mask < 4; ++mask) {
        KiGame before = owned;
        assert(ki_game_reset_players(&restored, 0, 1, mask));
        const KiActorAiState zero = {0};
        for (unsigned p = 0; p < 2; ++p) {
            same_owner(&restored.combat.ai_actors[p], &zero);
        }
        for (unsigned p = 0; p < 2; ++p) {
            assert(restored.combat.guards[p].source_air == 0);
        }
        same_game(&owned, &before);
    }
    ki_game_reset(&restored);
    const KiActorAiState zero = {0};
    for (unsigned p = 0; p < 2; ++p) {
        same_owner(&restored.combat.ai_actors[p], &zero);
    }
    for (unsigned p = 0; p < 2; ++p) {
        assert(restored.combat.guards[p].source_air == 0);
    }
}

static unsigned replay(const uint8_t *bank, const char *input_path) {
    FILE *input = fopen(input_path, "r");
    assert(input);
    KiGame game, resumed, unrelated;
    assert(ki_game_reset_players(&game, 0, 1, 0));
    assert(ki_game_reset_players(&unrelated, 1, 0, 0));
    unsigned tick = 0, contacts = 0, held[2];
    while (fscanf(input, "%u %u", &held[0], &held[1]) == 2) {
        unsigned hits[2];
        for (unsigned p = 0; p < 2; ++p) {
            game.combat.ai_actors[p] = seed(p);
            hits[p] = game.combat.players[p].hits;
        }
        uint8_t data[KI_GAME_STATE_CAPACITY];
        size_t n = ki_game_save(&game, data, sizeof data);
        assert(ki_game_load(&resumed, data, n));
        KiTickInput controls = {.tick = tick, .held = {(uint16_t)held[0], (uint16_t)held[1]}};
        assert(ki_game_step(&game, bank, &controls));
        KiTickInput noise = {.tick = tick, .held = {0, 0}};
        assert(ki_game_step(&unrelated, bank, &noise));
        assert(ki_game_step(&resumed, bank, &controls));
        same_game(&game, &resumed);
        for (unsigned p = 0; p < 2; ++p) {
            KiActorAiState expected = seed(p);
            if (game.combat.players[p].hits > hits[p]) {
                expected.history_cursor = expected.reserved_d5 = 0;
                expected.hint.category = expected.hint.delay = 0;
                ++contacts;
                printf("admitted native contact tick=%u attacker=%u D8=%u\n", tick, p,
                       expected.hint.cooldown);
            }
            same_owner(&game.combat.ai_actors[p], &expected);
        }
        ++tick;
    }
    assert(fclose(input) == 0 && tick == 100 && contacts > 0);
    return contacts;
}

int main(int argc, char **argv) {
    assert(argc == 5);
    persistence(argv[3], argv[4]);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank);
    assert(fread(bank, 1, KI_FX_BYTES, file) == KI_FX_BYTES);
    assert(fclose(file) == 0);
    unsigned contacts = replay(bank, argv[2]);
    free(bank);
    printf("actor owner: raw-byte codec, transactional rejection, independent resets, "
           "100 interleaved/restored native ticks, %u contacts passed\n",
           contacts);
    return 0;
}
