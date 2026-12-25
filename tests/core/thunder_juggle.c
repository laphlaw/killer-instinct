#include "controller_fixture.h"
#include "core/generated/hit_effects_data.h"
#include <assert.h>
#include <stdio.h>

static uint8_t bank[KI_FX_BYTES];

static void replay(unsigned seat, unsigned opponent, uint8_t fixes) {
    KiGame game;
    const unsigned victim = 1 - seat;
    assert(ki_controller_fixture_setup(&game, (KiControllerFixture){
                                                  .fighter = KI_CHARACTER_THUNDER,
                                                  .opponent = opponent,
                                                  .player = seat,
                                                  .facing = seat ? -1 : 1,
                                                  .distance_q8 = 48 * 256,
                                              }));
    assert(game.combat.bug_fixes == 0);
    game.combat.bug_fixes = fixes;
    uint8_t saved[KI_GAME_STATE_CAPACITY];
    const size_t size = ki_game_save(&game, saved, sizeof saved);
    assert(size && ki_game_load(&game, saved, size));
    assert(game.combat.bug_fixes == fixes);

    enum { LEFT = 1, RIGHT = 2, DOWN = 8, MP = 32, HP = 64, HK = 512 };

    const uint16_t back = seat ? RIGHT : LEFT, forward = seat ? LEFT : RIGHT;

    const struct {
        unsigned tick;
        uint16_t held;
    } inputs[] = {
        /* HP Triplax, roundhouse, MP Reverse Triplax, roundhouse. */
        {0, back},
        {30, forward | HP},
        {31, forward},
        {65, forward | HK},
        {66, forward},
        {96, back | MP},
        {97, back},
        {131, back | HK},
        {132, back},
        /* Hold MP through the quarter-circle and release it on the launcher. */
        {154, DOWN | MP},
        {155, DOWN | back | MP},
        {156, back | MP},
        {160, back},
        {164, 0},
    };

    unsigned run = 0, juggle_hits = 0;
    const unsigned juggle_types[] = {81, 82, 81, 83};
    for (unsigned tick = 0; tick < 380; ++tick) {
        if (run + 1 < sizeof inputs / sizeof *inputs && inputs[run + 1].tick == tick) {
            ++run;
        }
        const unsigned serial = game.combat.hit_event.serial;
        KiTickInput input = {.tick = tick};
        input.held[seat] = inputs[run].held;
        assert(ki_game_step(&game, bank, &input));
        assert(!game.combat.players[0].error && !game.combat.players[1].error &&
               !game.effects.errors);
        if (game.combat.hit_event.serial != serial && serial >= 12) {
            assert(juggle_hits < sizeof juggle_types / sizeof *juggle_types);
            assert(game.combat.hit_event.hit_type == juggle_types[juggle_hits]);
            assert(game.combat.hit_event.attacker == seat &&
                   game.combat.hit_event.victim == victim);
            assert(game.simulation.fighters[victim].airborne);
            ++juggle_hits;
        }
    }
    const bool full_ender =
        opponent != KI_CHARACTER_JAGO || (fixes & KI_BUG_FIX_THUNDER_JUGGLE_JAGO);
    assert(juggle_hits == (full_ender ? 4u : 3u));
    assert(game.combat.hit_event.serial == 12 + juggle_hits);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    FILE *file = fopen(argv[1], "rb");
    assert(file && fread(bank, 1, sizeof bank, file) == sizeof bank && !fclose(file));
    for (unsigned seat = 0; seat < 2; ++seat) {
        replay(seat, KI_CHARACTER_JAGO, 0);
        replay(seat, KI_CHARACTER_JAGO, KI_BUG_FIX_TJ_ULTRA_RIPTOR);
        replay(seat, KI_CHARACTER_JAGO, KI_BUG_FIX_THUNDER_JUGGLE_JAGO);
        replay(seat, KI_CHARACTER_JAGO, KI_BUG_FIX_MASK);
        replay(seat, KI_CHARACTER_FULGORE, 0);
        replay(seat, KI_CHARACTER_FULGORE, KI_BUG_FIX_THUNDER_JUGGLE_JAGO);
    }
    puts("THUNDER_JUGGLE_PASS Jago and Fulgore, fix on and off, both seats");
}
