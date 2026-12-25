#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>

enum { DOWN = 8, MP = 32, HP = 64 };

static uint8_t bank[KI_FX_BYTES];

static void step(KiGame *game, unsigned seat, unsigned held) {
    KiTickInput input = {.tick = game->simulation.tick};
    input.held[seat] = held;
    assert(ki_game_step(game, bank, &input));
    assert(!game->combat.players[seat].error && !game->effects.errors);
}

static unsigned fireball(KiGame *game, unsigned seat, unsigned forward, unsigned action) {
    step(game, seat, DOWN);
    step(game, seat, DOWN | forward);
    step(game, seat, forward | HP);
    assert(game->combat.players[seat].action == action);
    unsigned shots = 0;
    uint32_t previous = 0;
    for (unsigned i = 0; i < 100; ++i) {
        step(game, seat, 0);
        uint32_t live = 0;
        for (unsigned slot = 2; slot < 32; ++slot) {
            const KiEffect *effect = &game->effects.actors[slot];
            if (effect->type == 18 && effect->owner == seat) {
                uint32_t bit = UINT32_C(1) << slot;
                live |= bit;
                shots += !(previous & bit);
            }
        }
        previous = live;
    }
    assert(!game->combat.players[seat].active);
    return shots;
}

static void play(unsigned seat) {
    KiGame game;
    assert(ki_game_reset_characters(&game, seat ? KI_CHARACTER_COMBO : KI_CHARACTER_EYEDOL,
                                    seat ? KI_CHARACTER_EYEDOL : KI_CHARACTER_COMBO));
    game.simulation.stage = KI1_STAGE_CASTLE_INTERIOR;
    const unsigned back = seat ? 2 : 1, forward = seat ? 1 : 2;
    KiVitalState *vitals = &game.combat.vitals[seat];
    vitals->life_q8 = 0x6d00;
    vitals->second_bar = seat;

    step(&game, seat, back | MP);
    assert(game.combat.players[seat].action == 14);
    for (unsigned i = 0; i < 45; ++i) {
        step(&game, seat, 0);
    }
    assert(vitals->life_q8 == 0x6d00);
    assert(fireball(&game, seat, forward, 32) == 3);
    assert(fireball(&game, seat, forward, 27) == 1);

    step(&game, seat, back | MP);
    for (unsigned i = 0; i < 60; ++i) {
        step(&game, seat, MP);
    }
    assert(game.combat.players[seat].action == 14 && game.combat.players[seat].active);
    assert(vitals->life_q8 == 0x7800 && vitals->second_bar == seat);
    assert(game.hud.players[seat].life_q8 == 0x7800);
    step(&game, seat, 0);
    assert(fireball(&game, seat, forward, 32) == 3);

    step(&game, seat, back | MP);
    for (unsigned i = 0; i < 45; ++i) {
        step(&game, seat, 0);
    }
    step(&game, seat, MP);
    for (unsigned i = 0; i < 25; ++i) {
        step(&game, seat, 0);
    }
    assert(!game.combat.players[seat].active);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank && !fclose(file));
    play(0);
    play(1);
    puts("EYEDOL_BOSS_MOVES_PASS");
}
