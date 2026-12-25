#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include "core/stages.h"
#include <assert.h>
#include <stdio.h>

static uint8_t bank[KI_FX_BYTES];

enum { LEFT = 1, RIGHT = 2, DOWN = 8, HK = 512, LATE_LASER_PRESS = 177 };

static void replay(unsigned seat, uint8_t fixes, unsigned laser_press, unsigned laser_hold,
                   unsigned expected_hits, bool knockdown) {
    KiGame game;
    assert(ki_game_reset_characters(&game, seat ? KI_CHARACTER_JAGO : KI_CHARACTER_FULGORE,
                                    seat ? KI_CHARACTER_FULGORE : KI_CHARACTER_JAGO));
    game.simulation.stage = KI1_STAGE_MOUNTAIN_TEMPLE;
    assert(!game.combat.bug_fixes);
    game.combat.bug_fixes = fixes;

    const unsigned victim = 1 - seat;
    const uint16_t forward = seat ? LEFT : RIGHT, back = seat ? RIGHT : LEFT;
    unsigned peak_hits = 0, contacts = 0;
    bool airborne = false, single_laser = false;
    for (unsigned tick = 0; tick < 250; ++tick) {
        KiTickInput input = {.tick = tick};
        if (tick < 48) {
            input.held[seat] = forward;
            input.held[victim] = back;
        } else if (tick >= 65 && tick < 105) {
            input.held[seat] = back;
            input.held[victim] = seat ? RIGHT : LEFT;
        } else if (tick == 105) {
            input.held[seat] = forward | HK;
        } else if (tick == 121) {
            input.held[seat] = HK;
        } else if (tick + 2 == laser_press) {
            input.held[seat] = forward | DOWN;
        } else if (tick + 1 == laser_press) {
            input.held[seat] = DOWN;
        } else if (tick >= laser_press && tick < laser_press + laser_hold) {
            input.held[seat] = back | DOWN | HK;
        }
        assert(ki_game_step(&game, bank, &input));
        assert(!game.combat.players[0].error && !game.combat.players[1].error &&
               !game.effects.errors);
        const unsigned hits = game.combat.commands[seat].hits;
        single_laser |= game.combat.commands[seat].action == 51;
        if (hits > peak_hits) {
            peak_hits = hits;
        }
        contacts = game.combat.hit_event.serial;
        airborne |= game.simulation.fighters[victim].airborne;
        if (tick == laser_press) {
            /* Round-trip the input history before the next tick can use it. */
            uint8_t saved[KI_GAME_STATE_CAPACITY];
            const size_t size = ki_game_save(&game, saved, sizeof saved);
            assert(size && ki_game_load(&game, saved, size));
            assert(game.combat.bug_fixes == fixes);
        }
    }
    const bool late = laser_press == LATE_LASER_PRESS;
    assert(peak_hits == expected_hits && airborne == knockdown);
    assert(single_laser == (knockdown || late));
    assert(contacts == expected_hits + late);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank && !fclose(file));

    const uint8_t fix = KI_BUG_FIX_FULGORE_EYE_LASER;
    for (unsigned seat = 0; seat < 2; ++seat) {
        replay(seat, 0, 149, 1, 4, false);
        replay(seat, 0, 149, 10, 5, true);
        replay(seat, fix, 149, 10, 6, false);
        replay(seat, fix, 143, 1, 4, false); /* Seven frames before the gate. */
        for (unsigned press = 144; press <= 150; ++press) {
            replay(seat, fix, press, 1, 6, false);
        }
        replay(seat, 0, LATE_LASER_PRESS, 1, 4, false);
        replay(seat, fix, LATE_LASER_PRESS, 1, 4, false); /* Standalone laser after the gate. */
    }
    puts("FULGORE_EYE_LASER_PASS buffered HK, original knockdown and timing controls, both seats");
}
