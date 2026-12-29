#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>

enum { DOWN = 8, LP = 16, MP = 32, HP = 64 };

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

static void headbutt(unsigned seat, unsigned opponent, uint8_t fixes, unsigned defense,
                     unsigned impact_tick) {
    KiGame game;
    assert(ki_game_reset_characters(&game, seat ? opponent : KI_CHARACTER_EYEDOL,
                                    seat ? KI_CHARACTER_EYEDOL : opponent));
    game.simulation.stage = KI1_STAGE_MOUNTAIN_TEMPLE;
    assert(!game.combat.bug_fixes);
    game.combat.bug_fixes = fixes;
    const unsigned back = seat ? 2 : 1, forward = seat ? 1 : 2, victim = 1 - seat;
    const KiHitEvent *hit = &game.combat.hit_event;
    for (unsigned t = 0; t < 65; ++t) {
        KiTickInput input = {.tick = t};
        if (t >= 2 && t < 7) {
            input.held[seat] = back;
        } else if (t == 7) {
            input.held[seat] = forward | LP;
        }
        input.held[victim] = defense;
        assert(ki_game_step(&game, bank, &input));
        assert(!game.combat.players[0].error && !game.combat.players[1].error &&
               !game.effects.errors);
        if (t == 7) {
            assert(game.combat.players[seat].action == 10);
        }
        assert(hit->serial == (impact_tick && t + 1 >= impact_tick));
        if (t + 1 == impact_tick) {
            assert(hit->attacker == seat && hit->victim == victim && hit->hit_type == 24);
            assert(defense == forward ? hit->damage_q8 == 512 : hit->damage_q8 > 512);
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank && !fclose(file));
    play(0);
    play(1);
    const uint8_t fix = KI_BUG_FIX_EYEDOL_HEADBUTT;
    for (unsigned seat = 0; seat < 2; ++seat) {
        /* Arcade v1.5d misses standing Fulgore and hits crouching Fulgore on tick 34. */
        headbutt(seat, KI_CHARACTER_FULGORE, 0, 0, 0);
        headbutt(seat, KI_CHARACTER_FULGORE, 0, DOWN, 34);
        headbutt(seat, KI_CHARACTER_FULGORE, fix, 0, 34);
        headbutt(seat, KI_CHARACTER_FULGORE, fix, DOWN, 34);
        headbutt(seat, KI_CHARACTER_FULGORE, fix, seat ? 1 : 2, 39); /* Standing block. */
        headbutt(seat, KI_CHARACTER_COMBO, fix, 0, 34);
    }
    puts("EYEDOL_BOSS_MOVES_PASS");
}
