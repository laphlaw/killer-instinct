/* Source-qualified type31 expiration only:04FD8->045AC->054D0.
 * Conditioned native owners, not natural complete afterimage/GP1 acceptance.
 * CLI: actual immutable effects-bank. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static KiEffect seeded(unsigned timer) {
    KiEffect e;
    memset(&e, 0x5a, sizeof e);
    /* Keep the actual type31 codec admission; seed every other represented
     * field, including raw unrelated aliases, to detect partial cleanup. */
    e.type = 31;
    e.owner = 1;
    e.character = KI_CHARACTER_COMBO;
    e.group = 77;
    e.palette = 67;
    e.timer = (int)timer;
    e.script = 0;
    e.glow = 0;
    e.stretch_x = e.stretch_y = 0;
    e.facing = 1;
    e.x = 12345;
    e.y = 2048;
    e.z = 68608;
    e.sx = 0x12345678;
    e.sy = -0x1234567;
    e.scale = 1234;
    return e;
}

static void cleared(const KiEffect *effect) {
    KiEffect zero;
    memset(&zero, 0, sizeof zero);
    /* This full native object comparison also checks padding zeroed by the
     * full-block operation; padding is never a wire/checkpoint authority. */
    assert(!memcmp(effect, &zero, sizeof zero));
}

static void same_game(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912);
    assert(ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void unexpected_actor(void *context, KiSimulation *simulation, unsigned actor) {
    (void)context;
    (void)simulation;
    (void)actor;
    assert(0 && "type31 must not enter projectile body");
}

static void unexpected_sound(void *context, const KiSoundEvent *event) {
    (void)context;
    (void)event;
    assert(0 && "type31 must not execute a sound VM");
}

static void expiration(const uint8_t *bank, unsigned slot) {
    KiEffectsState effects;
    ki_effects_reset(&effects);
    /* Inactive neighbors deliberately retain raw nonzero storage. The source
     * clear is one selected actor, not a pool-wide/inactive normalization. */
    for (unsigned i = 0; i < 32; ++i) {
        memset(&effects.actors[i], 0x55, sizeof effects.actors[i]);
        effects.actors[i].type = 0;
    }
    effects.actors[slot] = seeded(31);
    effects.active = 1;
    effects.peak = 7;
    effects.previous_fighter_x[0] = 123;
    effects.previous_fighter_x[1] = -456;
    KiEffectsState before = effects;
    KiSimulation simulation = {0}, prior = simulation;
    ki_effects_tick_actors_sound(&effects, bank, &simulation, NULL, unexpected_actor,
                                 unexpected_sound, NULL, 0);
    cleared(&effects.actors[slot]);
    for (unsigned i = 0; i < 32; ++i) {
        if (i != slot) {
            assert(!memcmp(&effects.actors[i], &before.actors[i], sizeof(KiEffect)));
        }
    }
    assert(!memcmp(effects.order, before.order, sizeof effects.order));
    assert(effects.rng == before.rng && effects.random_clock == before.random_clock);
    assert(!memcmp(effects.particles, before.particles, sizeof effects.particles));
    assert(!memcmp(effects.status, before.status, sizeof effects.status));
    assert(!memcmp(effects.previous_fighter_x, before.previous_fighter_x,
                   sizeof effects.previous_fighter_x));
    assert(effects.active == 0 && effects.peak == 7 && !effects.errors);
    assert(!memcmp(&simulation, &prior, sizeof simulation));
    /* Projection must not resurrect a deleted coordinate from retained world
     * values. Inactive neighbors also keep their raw coordinates. */
    ki_effects_project(&effects, &simulation);
    cleared(&effects.actors[slot]);
    for (unsigned i = 0; i < 32; ++i) {
        if (i != slot) {
            assert(!memcmp(&effects.actors[i], &before.actors[i], sizeof(KiEffect)));
        }
    }
}

static void retained(const uint8_t *bank) {
    KiGame game;
    assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    KiEffectsState *effects = &game.effects;
    effects->actors[2] = seeded(30);
    effects->active = effects->peak = 1;
    KiEffectsState before = *effects;
    KiEffect expected = before.actors[2];
    expected.timer = 31;
    int32_t projected[3];
    ki_effects_project_point(&game.simulation, expected.x, expected.y, expected.z, projected);
    expected.sx = projected[0];
    expected.sy = projected[1];
    expected.scale = projected[2] >> 9;
    ki_effects_tick_actors_sound(effects, bank, &game.simulation, NULL, unexpected_actor,
                                 unexpected_sound, NULL, 0);
    assert(!memcmp(&effects->actors[2], &expected, sizeof expected));
    for (unsigned i = 0; i < 32; ++i) {
        if (i != 2) {
            assert(!memcmp(&effects->actors[i], &before.actors[i], sizeof(KiEffect)));
        }
    }
    /* Actor2 moves to original painter position31; the final slot31 stayslast. */
    assert(effects->order[0] == 0 && effects->order[1] == 1);
    for (unsigned i = 2; i < 30; ++i) {
        assert(effects->order[i] == i + 1);
    }
    assert(effects->order[30] == 2 && effects->order[31] == 31);
    assert(effects->rng == before.rng && effects->random_clock == before.random_clock);
    assert(effects->active == 1 && effects->peak == 1 && !effects->errors);
    uint8_t data[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&game, data, sizeof data) == 94912);
    KiGame restored;
    assert(ki_game_load(&restored, data, 94912));
    same_game(&game, &restored);
    ki_effects_tick_actors(effects, bank, &game.simulation, NULL, NULL);
    ki_effects_tick_actors(&restored.effects, bank, &restored.simulation, NULL, NULL);
    cleared(&game.effects.actors[2]);
    cleared(&restored.effects.actors[2]);
    same_game(&game, &restored);
}

static void replay(const uint8_t *bank) {
    KiGame game, resumed, other;
    assert(ki_game_reset_players(&game, KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE, 0));
    assert(ki_game_reset_players(&other, KI_CHARACTER_FULGORE, KI_CHARACTER_COMBO, 0));
    game.effects.actors[2] = seeded(30);
    game.effects.active = game.effects.peak = 1;
    other.effects.actors[2] = seeded(31);
    other.effects.active = other.effects.peak = 1;
    uint8_t checkpoint[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&game, checkpoint, sizeof checkpoint) == 94912);
    assert(ki_game_load(&resumed, checkpoint, 94912));
    unsigned restores = 1;
    for (unsigned tick = 0; tick < 12; ++tick) {
        /* Restore the last live31 boundary and a later already-cleared owner. */
        if (tick == 1 || tick == 3) {
            assert(ki_game_save(&game, checkpoint, sizeof checkpoint) == 94912);
            assert(ki_game_load(&resumed, checkpoint, 94912));
            ++restores;
        }
        KiTickInput input = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, bank, &input));
        KiTickInput noise = {.tick = other.simulation.tick};
        assert(ki_game_step(&other, bank, &noise));
        if (tick == 5) {
            assert(ki_game_reset_players(&other, KI_CHARACTER_FULGORE, KI_CHARACTER_COMBO, 0));
        }
        assert(ki_game_step(&resumed, bank, &input));
        same_game(&game, &resumed);
        if (!tick) {
            assert(game.effects.actors[2].type == 31 && game.effects.actors[2].timer == 31);
        } else {
            cleared(&game.effects.actors[2]);
            cleared(&resumed.effects.actors[2]);
        }
    }
    assert(restores == 3 && !game.effects.errors && !resumed.effects.errors);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file);
    uint8_t *bank = malloc(KI_FX_BYTES);
    assert(bank);
    assert(fread(bank, 1, KI_FX_BYTES, file) == KI_FX_BYTES && fclose(file) == 0);
    expiration(bank, 2);
    expiration(bank, 17);
    expiration(bank, 31);
    retained(bank);
    replay(bank);
    free(bank);
    puts("type31: full represented actor clear at32/retained31, neighbor/order/RNG isolation, "
         "codec and12 restored/interleaved public-game ticks PASS; SOURCE-CONDITIONED");
    return 0;
}
