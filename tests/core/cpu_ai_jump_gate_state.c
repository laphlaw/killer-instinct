/* Actual raw actor46 owner, codec and existing native response producer.
 * Native response contexts are conditioned; not whole-contact predicates or
 * natural arcade jump acceptance. CLI: effects-bank input v65-state-stream. */
#include "checkpoint_version.h"
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/combat/combat.c"
#include <stdio.h>

enum { STATE_BYTES = 94912, PRIOR_BYTES = 94540, OWNER_OFFSET = PRIOR_BYTES };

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
    assert(ki_game_save(b, y, sizeof y) == sizeof y && !memcmp(x, y, sizeof x));
}

static void rejected(KiGame *game, const uint8_t *data, size_t size) {
    KiGame before;
    memcpy(&before, game, sizeof before);
    assert(!ki_game_load(game, data, size) && !memcmp(game, &before, sizeof before));
}

static void codec(void) {
    KiGame game, restored, other;
    assert(ki_game_reset_players(&game, 0, 1, 0));
    assert(ki_game_reset_players(&other, 1, 0, 3));
    other.combat.jump_gate[0] = 128;
    other.combat.jump_gate[1] = 255;
    KiGame untouched = other;
    uint8_t data[STATE_BYTES], bad[STATE_BYTES], saved[STATE_BYTES];
    static const uint8_t values[] = {0, 1, 127, 128, 255};
    assert(ki_game_save(&game, NULL, 0) == STATE_BYTES);
    for (unsigned a = 0; a < sizeof values; ++a) {
        for (unsigned b = 0; b < sizeof values; ++b) {
            game.combat.jump_gate[0] = values[a];
            game.combat.jump_gate[1] = values[b];
            KiGame before = game;
            assert(ki_game_save(&game, data, sizeof data) == sizeof data);
            assert(le32(data) == 0x5347494b && le32(data + 4) == CHECKPOINT_VERSION &&
                   le32(data + 8) == STATE_BYTES);
            assert(le32(data + 12) == digest(data, sizeof data));
            assert(le32(data + OWNER_OFFSET) == values[a] &&
                   le32(data + OWNER_OFFSET + 4) == values[b]);
            same_game(&game, &before);
            assert(ki_game_load(&restored, data, sizeof data));
            assert(restored.combat.jump_gate[0] == values[a] &&
                   restored.combat.jump_gate[1] == values[b]);
            same_game(&game, &restored);
            same_game(&other, &untouched);
        }
    }
    for (unsigned p = 0; p < 2; ++p) {
        /* All four U8 wire bytes belong to one scalar, not packed adjacent
         * owners: nonzero upper bytes must reject instead of truncating. */
        for (unsigned byte = 0; byte < 4; ++byte) {
            memcpy(bad, data, sizeof bad);
            put32(bad + OWNER_OFFSET + p * 4, 0);
            bad[OWNER_OFFSET + p * 4 + byte] = 1;
            repair(bad, sizeof bad);
            if (byte) {
                rejected(&restored, bad, sizeof bad);
            } else {
                assert(ki_game_load(&restored, bad, sizeof bad));
                assert(restored.combat.jump_gate[p] == 1);
                assert(ki_game_save(&restored, saved, sizeof saved) == sizeof saved);
                assert(!memcmp(saved, bad, sizeof saved));
            }
        }
        for (unsigned v = 0; v < 2; ++v) {
            memcpy(bad, data, sizeof bad);
            put32(bad + OWNER_OFFSET + p * 4, v ? UINT32_MAX : 256);
            repair(bad, sizeof bad);
            rejected(&restored, bad, sizeof bad);
        }
    }
    memset(bad, 0xa5, sizeof bad);
    assert(!ki_game_save(&game, bad, sizeof bad - 1));
    for (size_t i = 0; i < sizeof bad; ++i) {
        assert(bad[i] == 0xa5);
    }
    rejected(&restored, NULL, sizeof data);
    rejected(&restored, data, sizeof data - 1);
    memcpy(bad, data, sizeof bad);
    put32(bad + 4, 65);
    rejected(&restored, bad, sizeof bad);
    memcpy(bad, data, sizeof bad);
    put32(bad + 8, PRIOR_BYTES);
    rejected(&restored, bad, sizeof bad);
    memcpy(bad, data, sizeof bad);
    bad[OWNER_OFFSET] ^= 1;
    rejected(&restored, bad, sizeof bad);
    for (unsigned mask = 0; mask < 4; ++mask) {
        assert(ki_game_reset_players(&restored, mask & 1, (mask + 1) & 1, mask));
        assert(!restored.combat.jump_gate[0] && !restored.combat.jump_gate[1]);
        same_game(&other, &untouched);
    }
    ki_game_reset(&restored);
    assert(!restored.combat.jump_gate[0] && !restored.combat.jump_gate[1]);
}

typedef struct {
    KiGame *game;
    unsigned attacker, victim, mode, hit_seen, absorb_seen;
    uint8_t before, other;
} Probe;

static bool expected_blocked(unsigned mode) {
    return mode >= 1 && mode <= 3;
}

static void observed_hit(void *context, const KiSimulation *simulation, unsigned attacker,
                         unsigned victim, const uint8_t *visual, bool blocked,
                         const KiFighter *physical) {
    Probe *q = context;
    (void)simulation;
    (void)physical;
    assert(attacker == q->attacker && victim == q->victim && blocked == expected_blocked(q->mode));
    assert(q->game->combat.jump_gate[victim] == (blocked ? 12 : q->before));
    assert(q->game->combat.jump_gate[attacker] == q->other);
    if (blocked) {
        assert(visual[0] == 255 && visual[18] == 20);
    }
    ++q->hit_seen;
}

static void observed_sound(void *context, const KiSoundEvent *event) {
    Probe *q = context;
    if (event->source != 0x880095b4u) {
        return;
    }
    /* Absorption resource/sound occurs before0967C. The later hit observer
     * must see12, so moving the producer ahead of or after callbacks fails. */
    assert(q->mode == 2 && event->value == 0x12d && event->side == q->victim);
    assert(q->game->combat.jump_gate[q->victim] == q->before);
    assert(q->game->combat.jump_gate[q->attacker] == q->other);
    ++q->absorb_seen;
}

static unsigned producers(void) {
    unsigned count = 0;
    for (unsigned attacker = 0; attacker < 2; ++attacker) {
        for (unsigned mode = 0; mode < 5; ++mode) {
            KiGame game, resumed, other;
            assert(ki_game_reset_players(&game, attacker ? KI_CHARACTER_SPINAL : KI_CHARACTER_COMBO,
                                         attacker ? KI_CHARACTER_COMBO : KI_CHARACTER_SPINAL, 0));
            unsigned victim = 1 - attacker;
            game.combat.jump_gate[victim] = 255;
            game.combat.jump_gate[attacker] = 128;
            game.combat.commands[attacker].action = 17;
            game.combat.players[victim].flags = mode == 1 ? 8 : 0;
            game.combat.guards[victim].active = mode == 1;
            game.combat.guards[victim].guard_class = 0;
            game.combat.commands[victim].absorb_enabled = mode >= 2;
            game.combat.commands[victim].charge_count = mode >= 3 ? 5 : 0;
            game.combat.commands[victim].absorb_overflow = mode >= 2 ? 1 : 0;
            if (mode == 3) {
                game.combat.commands[victim].absorb_overflow = 0;
            }
            /* Immutable Combo hit0 reaches ordinary guard kind0/table[0]; hit26
             * has signed response13<0 and reaches the existing absorption route. */
            unsigned hit = mode >= 2 ? 26 : 0;
            assert(hit_defs[KI_CHARACTER_COMBO][0][19] == 0 && block_eligibility[0] == 1);
            assert((int8_t)hit_defs[KI_CHARACTER_COMBO][26][19] < 0);
            unsigned life = game.combat.vitals[victim].life_q8;
            uint8_t data[STATE_BYTES];
            assert(ki_game_save(&game, data, sizeof data) == sizeof data);
            assert(ki_game_load(&resumed, data, sizeof data));
            Probe q = {.game = &game,
                       .attacker = attacker,
                       .victim = victim,
                       .mode = mode,
                       .before = 255,
                       .other = 128};
            KiCombatHooks hooks = {
                .context = &q, .hit = observed_hit, .sound = observed_sound, .sound_context = &q};
            apply_hit(&game.combat, &hooks, &game.simulation, attacker, hit, NULL);
            assert(q.hit_seen == 1 && q.absorb_seen == (unsigned)(mode == 2));
            assert(game.combat.jump_gate[victim] == (expected_blocked(mode) ? 12 : 255));
            assert(game.combat.jump_gate[attacker] == 128);
            if (mode == 2 || mode == 3) {
                assert(game.combat.vitals[victim].life_q8 == life);
            }
            assert(ki_game_reset_players(&other, 0, 1, 0));
            other.combat.jump_gate[0] = 73;
            other.combat.jump_gate[1] = 91;
            apply_hit(&other.combat, NULL, &other.simulation, 0, 0, NULL);
            apply_hit(&resumed.combat, NULL, &resumed.simulation, attacker, hit, NULL);
            same_game(&game, &resumed);
            assert(!(game.combat.players[0].error | game.combat.players[1].error |
                     game.effects.errors));
            ++count;
        }
    }
    return count;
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
        assert(n == sizeof old && le32(old) == 0x5347494b && le32(old + 4) == 65 &&
               le32(old + 8) == PRIOR_BYTES);
        assert(le32(old + 12) == digest(old, sizeof old));
        rejected(&decoded, old, sizeof old);
        /* Fixture adaptation tests every old payload byte through the codec;
         * it does not enable backward-format loading or claim original replay. */
        memset(current, 0, sizeof current);
        memcpy(current, old, sizeof old);
        put32(current + 4, CHECKPOINT_VERSION);
        put32(current + 8, STATE_BYTES);
        put32(current + OWNER_OFFSET, (count + 128) & 255);
        put32(current + OWNER_OFFSET + 4, (count + 255) & 255);
        repair(current, sizeof current);
        assert(ki_game_load(&decoded, current, sizeof current));
        assert(ki_game_save(&decoded, saved, sizeof saved) == sizeof saved);
        assert(!memcmp(saved + 16, old + 16, PRIOR_BYTES - 16) &&
               !memcmp(saved, current, sizeof saved));
        ++count;
    }
    assert(!ferror(file) && fclose(file) == 0 && count > 0);
    return count;
}

static unsigned replay(const uint8_t *bank, const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    KiGame game, resumed, other;
    assert(ki_game_reset_players(&game, 0, 1, 0) && ki_game_reset_players(&other, 1, 0, 0));
    game.combat.jump_gate[0] = 255;
    game.combat.jump_gate[1] = 128;
    other.combat.jump_gate[0] = 111;
    other.combat.jump_gate[1] = 219;
    uint8_t data[STATE_BYTES];
    assert(ki_game_save(&game, data, sizeof data) == sizeof data);
    assert(ki_game_load(&resumed, data, sizeof data));
    unsigned tick = 0, held[2], restores = 1;
    while (fscanf(file, "%u %u", held, held + 1) == 2) {
        if (tick == 32 || tick == 58 || tick == 83) {
            assert(ki_game_save(&game, data, sizeof data) == sizeof data &&
                   ki_game_load(&resumed, data, sizeof data));
            ++restores;
        }
        KiTickInput input = {.tick = tick, .held = {(uint16_t)held[0], (uint16_t)held[1]}};
        assert(ki_game_step(&game, bank, &input));
        KiTickInput noise = {.tick = other.simulation.tick, .held = {0, 0}};
        assert(ki_game_step(&other, bank, &noise));
        if (tick == 57) {
            assert(ki_game_reset_players(&other, 1, 0, 0));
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
    unsigned contexts = producers(), states = retained_prefix(argv[3]);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank);
    assert(fread(bank, 1, KI_FX_BYTES, file) == KI_FX_BYTES && fclose(file) == 0);
    unsigned ticks = replay(bank, argv[2]);
    free(bank);
    printf("jump46: raw-byte bothslot codec/invalidload/reset, %u conditioned actual response "
           "contexts/callback order, "
           "%u unreseeded interleaved restored ticks, %u retained v65 payload roundtrips PASS\n",
           contexts, ticks, states);
    return 0;
}
