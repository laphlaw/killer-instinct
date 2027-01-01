/* Replay arcade v1.5d Flaming Bat clashes. */
#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>

static void verify_clash(const uint8_t *bank, bool two_bats) {
    KiGame game;
    assert(ki_game_reset_characters(&game, two_bats ? KI_CHARACTER_SABREWULF : KI_CHARACTER_EYEDOL,
                                    KI_CHARACTER_SABREWULF));
    const unsigned fireball[] = {8, 8, 10, 10, 2, 2, 18};
    const unsigned left_bat[] = {8, 8, 9, 9, 17};
    const unsigned right_bat[] = {8, 8, 10, 10, 18};
    unsigned bat_slots[2] = {0};
    for (unsigned t = 0; t < 200; ++t) {
        KiTickInput in = {.tick = game.simulation.tick};
        if (t >= 15 && t < 65) {
            in.held[0] = 1;
            in.held[1] = 2;
        }
        if (two_bats && t >= 116 && t < 121) {
            in.held[0] = left_bat[t - 116];
        }
        if (!two_bats && t >= 114 && t < 121) {
            in.held[0] = fireball[t - 114];
        }
        if (t >= 116 && t < 121) {
            in.held[1] = right_bat[t - 116];
        }
        assert(ki_game_step(&game, bank, &in));
        assert(!game.combat.players[0].error && !game.combat.players[1].error &&
               !game.effects.errors);
        assert(!game.combat.vitals[0].received_hits && !game.combat.vitals[1].received_hits);
        for (unsigned i = 2; i < 32; ++i) {
            const KiEffect *e = &game.effects.actors[i];
            if (e->type == 18 && e->kind == 22) {
                bat_slots[e->owner] = i;
            }
        }
        const KiEffect *bat = &game.effects.actors[bat_slots[1]];
        if (!two_bats && bat_slots[1] && bat->kind == 20) {
            assert(bat->return_speed == 0x140 && bat->return_ticks == 39);
            for (unsigned i = 2; i < 32; ++i) {
                const KiEffect *e = &game.effects.actors[i];
                assert(e->type != 18 || e->owner == 1);
            }
            return;
        }
        const KiEffect *other_bat = &game.effects.actors[bat_slots[0]];
        if (two_bats && bat_slots[0] && bat_slots[1] && bat->kind == 20 && other_bat->kind == 20) {
            assert(bat->return_speed == -0x140 && other_bat->return_speed == -0x140);
            for (unsigned i = 2; i < 32; ++i) {
                const KiEffect *e = &game.effects.actors[i];
                if (e->type == 17 && (e->victim == bat_slots[0] || e->victim == bat_slots[1])) {
                    unsigned source = e->victim;
                    uint8_t saved[KI_GAME_STATE_CAPACITY];
                    size_t size = ki_game_save(&game, saved, sizeof saved);
                    assert(size && ki_game_load(&game, saved, size));
                    assert(game.effects.actors[i].victim == source);
                    return;
                }
            }
            assert(0 && "The two bats should spawn the arcade clash effect");
        }
    }
    assert(0 && "The fireball must clash with and return the flying bat");
}

static void result_projection(const uint8_t *bank) {
    for (unsigned countdown = 61; countdown <= 62; ++countdown) {
        KiGame game;
        assert(ki_game_reset_characters(&game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF));
        for (unsigned i = 0; i < 90; ++i) {
            KiTickInput in = {.tick = game.simulation.tick};
            assert(ki_game_step(&game, bank, &in));
        }
        game.combat.finishing.result_owner = 8;
        game.combat.finishing.result_ticks = countdown;
        unsigned slot = 2;
        while (slot < 32 && game.effects.actors[slot].type != 18) {
            ++slot;
        }
        assert(slot < 32);
        KiEffect before = game.effects.actors[slot];
        KiTickInput in = {.tick = game.simulation.tick};
        assert(ki_game_step(&game, bank, &in));
        const KiEffect *after = &game.effects.actors[slot];
        assert(after->type == 18 && (before.x != after->x || before.y != after->y));
        assert(game.combat.finishing.result_ticks == countdown - 1);
        bool projected = before.sx != after->sx || before.sy != after->sy ||
                         before.scale != after->scale;
        assert(projected == (countdown == 62));
    }
}

static void bat_contact(const uint8_t *bank, unsigned round, unsigned flags, int speed) {
    KiGame game;
    assert(ki_game_reset_characters(&game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF));
    ki_effects_reset(&game.effects);
    game.combat.round_ticks = round;
    KiEffect *bat = &game.effects.actors[2];
    *bat = (KiEffect){.type = 18,
                      .kind = 22,
                      .owner = 1,
                      .flags = flags,
                      .return_speed = speed,
                      .x = 47000,
                      .y = 21000,
                      .z = 68593,
                      .character = KI_CHARACTER_SABREWULF};
    KiCombatHooks hooks = {.effect_bank = bank};
    ki_combat_projectile_tick(&game.combat, &hooks, &game.effects, &game.simulation, 2);
    assert(bat->kind == 20);
    const KiEffect *drop = &game.effects.actors[3];
    if (round == 32 && flags == 192 && !speed) {
        assert(drop->type == 17 && drop->victim == 2);
        assert(drop->x == 47000 && drop->y == 21000 - 0xc00 && drop->z == 68593);
        assert(bat->return_ticks == 31);
    } else {
        assert(!drop->type && bat->return_ticks == 39);
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    static uint8_t bank[KI_FX_BYTES];
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof(bank), file) == sizeof(bank));
    fclose(file);
    result_projection(bank);
    bat_contact(bank, 32, 192, 0);
    bat_contact(bank, 33, 192, 0);
    bat_contact(bank, 31, 64, 0);
    bat_contact(bank, 32, 192, -320);
    verify_clash(bank, false);
    verify_clash(bank, true);
    puts("PROJECTILE_CLASH Eyedol fireball, two opposing bats, and effect checkpoint");
}
