#include "core/game/game.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>

static uint8_t bank[KI_FX_BYTES];

static void replay(unsigned seat, unsigned opponent, uint8_t fixes) {
    KiGame game;
    const unsigned victim = 1 - seat;
    assert(ki_game_reset_characters(&game, seat ? opponent : KI_CHARACTER_COMBO,
                                    seat ? KI_CHARACTER_COMBO : opponent));
    game.simulation.stage = KI1_STAGE_MOUNTAIN_TEMPLE;
    game.combat.vitals[victim].second_bar = game.hud.players[victim].second_bar = 1;
    game.combat.vitals[victim].life_q8 = game.hud.players[victim].life_q8 =
        game.hud.players[victim].display_q8 = 0x3000;
    assert(game.combat.bug_fixes == 0);
    game.combat.bug_fixes = fixes;
    uint8_t saved[KI_GAME_STATE_CAPACITY];
    const size_t size = ki_game_save(&game, saved, sizeof saved);
    assert(size && ki_game_load(&game, saved, size));
    assert(game.combat.bug_fixes == fixes);

    enum { LEFT = 1, RIGHT = 2, LP = 16, MP = 32, HP = 64 };

    const uint16_t forward = seat ? LEFT : RIGHT, back = seat ? RIGHT : LEFT;
    for (unsigned tick = 0; tick < 400; ++tick) {
        KiTickInput input = {.tick = tick};
        /* Walk into range, charge the LP rush, then cancel the MP auto-double into Ultra. */
        if (tick < 38) {
            input.held[seat] = forward;
            input.held[victim] = back;
        } else if (tick >= 48 && tick < 78) {
            input.held[seat] = back;
        } else if (tick >= 78 && tick < 80) {
            input.held[seat] = forward;
        } else if (tick == 80) {
            input.held[seat] = forward | LP;
        } else if (tick == 99) {
            input.held[seat] = MP;
        } else if (tick >= 111 && tick < 131) {
            input.held[seat] = forward;
        } else if (tick == 131) {
            input.held[seat] = back | HP;
        }
        assert(ki_game_step(&game, bank, &input));
        assert(!game.combat.players[0].error && !game.combat.players[1].error &&
               !game.effects.errors);
        if (game.combat.announcer.ultra_mode == 2) {
            const bool full_ultra = opponent != KI_CHARACTER_RIPTOR || fixes;
            assert(game.combat.hit_event.serial == (full_ultra ? 21 : 19));
            assert((game.combat.hit_event.hit_type == 102) == full_ultra);
            if (full_ultra) {
                assert(game.combat.commands[seat].hits == 21);
                assert(game.simulation.fighters[victim].airborne);
            }
            return;
        }
    }
    assert(0 && "TJ's Ultra did not complete");
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank && !fclose(file));
    for (unsigned seat = 0; seat < 2; ++seat) {
        replay(seat, KI_CHARACTER_FULGORE, 0);
        replay(seat, KI_CHARACTER_FULGORE, KI_BUG_FIX_TJ_ULTRA_RIPTOR);
        replay(seat, KI_CHARACTER_RIPTOR, 0);
        replay(seat, KI_CHARACTER_RIPTOR, KI_BUG_FIX_TJ_ULTRA_RIPTOR);
    }
    puts("TJ_ULTRA_PASS Riptor and Fulgore, fix on and off, both seats");
}
