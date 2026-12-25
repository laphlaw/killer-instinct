/* Inactive stage0 axis leaf through actual KiGame owners. Optional CLI: absolute
 * pass3 root. Original captures are natural or CONDITIONED as labeled below;
 * mapping their world words into native owners is always CONDITIONED. No AI,
 * actor scheduler, clock, fourth source output7b54 or live movement runs here. */
#include "core/game/game.h"
#include "core/stages.h"
#include <assert.h>
#include <fenv.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int32_t x[2], depth[2], before[3], after[3];
} Fixture;

static int32_t signed_word(uint32_t word) {
    return word <= INT32_MAX ? (int32_t)word : -1 - (int32_t)(UINT32_MAX - word);
}

static uint32_t word(const uint8_t *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void initialize(KiGame *game) {
    memset(game, 0, sizeof *game);
    assert(ki_game_reset_players(game, KI_CHARACTER_COMBO, KI_CHARACTER_SABREWULF, 0));
    game->simulation.stage = 0;
    game->simulation.separation_distance_q8 = 123456;
    game->simulation.axis_x = -123;
    game->simulation.axis_z = 77;
    game->simulation.tick = 107;
    game->previous_held[0] = 0x155;
    game->combat.ai_actors[0] = (KiActorAiState){255, 91, {17, 23, 99}};
    memset(&game->cpu_ai_state, 0xa5, sizeof game->cpu_ai_state);
    memset(game->cpu_ai_output, 0x9b, sizeof game->cpu_ai_output);
    game->cpu_ai_globals.selection_latch[3] = 231;
}

static void outputs(KiGame *game, const int32_t values[3]) {
    game->simulation.separation_distance_q8 = values[0];
    game->simulation.axis_x = values[1];
    game->simulation.axis_z = values[2];
}

static void coordinates(KiGame *game, const Fixture *fixture) {
    for (unsigned p = 0; p < 2; ++p) {
        game->simulation.fighters[p].x_q8 = fixture->x[p];
        game->simulation.fighters[p].depth_q8 = fixture->depth[p];
    }
}

static void checked(KiGame *game, bool supported, const int32_t expected_outputs[3]) {
    KiGame expected;
    memcpy(&expected, game, sizeof expected);
    if (supported) {
        outputs(&expected, expected_outputs);
    }
    fenv_t before, after;
    memset(&before, 0, sizeof before);
    memset(&after, 0, sizeof after);
    assert(!fegetenv(&before));
    int mode = fegetround(), flags = fetestexcept(FE_ALL_EXCEPT);
    assert(ki_simulation_axis_original_flat(&game->simulation) == supported);
    assert(fegetround() == mode && fetestexcept(FE_ALL_EXCEPT) == flags);
    assert(!fegetenv(&after) && !memcmp(&before, &after, sizeof before));
    assert(!memcmp(game, &expected, sizeof expected));
}

static void source_boundaries(void) {
    KiGame game;
    initialize(&game);
    const int32_t retained[3] = {123456, -123, 77};
    assert(!ki_simulation_axis_original_flat(NULL));
    for (unsigned stage = KI1_STAGE_CASTLE_INTERIOR; stage <= KI1_STAGE_TIGER_SHRINE; stage += 9) {
        game.simulation.stage = stage;
        checked(&game, false, retained);
    }
    game.simulation.stage = 0;
    game.simulation.fighters[0].x_q8 = 100000;
    game.simulation.fighters[1].x_q8 = 102999;
    game.simulation.fighters[0].depth_q8 = game.simulation.fighters[1].depth_q8 = 0;
    checked(&game, true, retained);
    game.simulation.fighters[0].x_q8 = INT32_MIN;
    game.simulation.fighters[1].x_q8 = 0;
    checked(&game, false, retained); /* Exactly2^31 CVT distance is unsupported. */
    game.simulation.fighters[1].x_q8 = INT32_MAX;
    checked(&game, false, retained);
    /* Largest positive single below2^31 remains a valid signed conversion. */
    game.simulation.fighters[1].x_q8 = -128;
    const int32_t largest[3] = {2147483520, 256, 0};
    checked(&game, true, largest);
    initialize(&game);
    game.simulation.fighters[0].x_q8 = game.simulation.fighters[1].x_q8 = 0;
    game.simulation.fighters[0].depth_q8 = -68609; /* Original Z=-1. */
    game.simulation.fighters[1].depth_q8 = -65608; /* Original Z=3000. */
    const int32_t signed_z[3] = {3001, 0, 256};
    checked(&game, true, signed_z);
    /* Adjacent native depth words cross ORIGINAL signed Z's sign boundary.
     * Subtracting native depths first would incorrectly see a near-zero gap. */
    /* Independently specified mapping: these native depths correspond to
     * original Z words2147483647 and-2147483648, respectively. */
    game.simulation.fighters[0].depth_q8 = 2147415039;
    game.simulation.fighters[1].depth_q8 = 2147415040;
    checked(&game, false, signed_z);
    initialize(&game);
    game.simulation.fighters[0].x_q8 = 16777217;
    game.simulation.fighters[1].x_q8 = 16780216;
    game.simulation.fighters[0].depth_q8 = game.simulation.fighters[1].depth_q8 = 0;
    const int32_t individual[3] = {3000, 256, 0};
    checked(&game, true, individual);
}

static void load_half(const char *root, const char *directory, unsigned index, bool post,
                      Fixture *fixture) {
    char path[4096];
    int n = snprintf(path, sizeof path, "%s/%s/%s-%u.bin", root, directory, post ? "post" : "pre",
                     index);
    assert(n > 0 && (size_t)n < sizeof path);
    FILE *file = fopen(path, "rb");
    assert(file);
    uint8_t *ram = malloc(0x800000);
    assert(ram);
    assert(fread(ram, 1, 0x800000, file) == 0x800000 && fgetc(file) == EOF);
    assert(!fclose(file));
    if (!post) {
        for (unsigned p = 0; p < 2; ++p) {
            unsigned base = 0x8bc00u + p * 256u;
            fixture->x[p] = signed_word(word(ram + base + 4));
            fixture->depth[p] = signed_word(word(ram + base + 8) - 68608u);
        }
    }
    const unsigned addresses[3] = {0x861f4, 0x87b4c, 0x87b50};
    for (unsigned i = 0; i < 3; ++i) {
        (post ? fixture->after : fixture->before)[i] = signed_word(word(ram + addresses[i]));
    }
    free(ram);
}

static void fixture_modes(const Fixture *fixture) {
    const int modes[4] = {FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO};
    for (unsigned i = 0; i < 4; ++i) {
        KiGame game;
        initialize(&game);
        coordinates(&game, fixture);
        outputs(&game, fixture->before);
        assert(!fesetround(modes[i]) && !feclearexcept(FE_ALL_EXCEPT));
        assert(!feraiseexcept(FE_INVALID | FE_DIVBYZERO | FE_INEXACT));
        checked(&game, true, fixture->after);
    }
}

static void same_wire(const KiGame *a, const KiGame *b) {
    uint8_t x[KI_GAME_STATE_CAPACITY], y[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(a, x, sizeof x);
    assert(n == 94912);
    assert(ki_game_save(b, y, sizeof y) == n && !memcmp(x, y, n));
}

static void restored_suffix(const Fixture *fixtures) {
    KiGame a, b, other;
    initialize(&a);
    initialize(&b);
    initialize(&other);
    coordinates(&a, fixtures);
    outputs(&a, fixtures[0].before);
    checked(&a, true, fixtures[0].after);
    uint8_t checkpoint[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&a, checkpoint, sizeof checkpoint);
    assert(n == 94912 && ki_game_load(&b, checkpoint, n));
    same_wire(&a, &b);
    /* Actual owner handoff: the next below-threshold call retains the previous
     * published49152/256/0, including after restore. Do NOT reseed outputs. */
    coordinates(&a, &fixtures[1]);
    coordinates(&b, &fixtures[1]);
    uint8_t isolated_handoff[KI_GAME_STATE_CAPACITY], again_handoff[KI_GAME_STATE_CAPACITY];
    assert(ki_game_save(&b, isolated_handoff, sizeof isolated_handoff) == n);
    checked(&a, true, fixtures[0].after);
    coordinates(&other, &fixtures[2]);
    outputs(&other, fixtures[2].before);
    checked(&other, true, fixtures[2].after);
    assert(ki_game_save(&b, again_handoff, sizeof again_handoff) == n &&
           !memcmp(isolated_handoff, again_handoff, n));
    checked(&b, true, fixtures[0].after);
    same_wire(&a, &b);
    /* Remaining independent original tuples require their captured old values;
     * reseeding below is conditioned-oracle setup, not an evolving match. */
    for (unsigned i = 1; i < 8; ++i) {
        coordinates(&a, &fixtures[i]);
        outputs(&a, fixtures[i].before);
        coordinates(&b, &fixtures[i]);
        outputs(&b, fixtures[i].before);
        uint8_t isolated[KI_GAME_STATE_CAPACITY], again[KI_GAME_STATE_CAPACITY];
        assert(ki_game_save(&b, isolated, sizeof isolated) == n);
        checked(&a, true, fixtures[i].after);
        coordinates(&other, &fixtures[8 - i]);
        outputs(&other, fixtures[8 - i].before);
        checked(&other, true, fixtures[8 - i].after);
        assert(ki_game_save(&b, again, sizeof again) == n && !memcmp(again, isolated, n));
        checked(&b, true, fixtures[i].after);
        same_wire(&a, &b);
    }
}

int main(int argc, char **argv) {
    assert(argc == 1 || (argc == 2 && argv[1][0] == '/'));
    fenv_t original;
    assert(!feholdexcept(&original));
    source_boundaries();
    if (argc == 2) {
        Fixture fixtures[8];
        memset(fixtures, 0, sizeof fixtures);
        load_half(argv[1], "axis-runtime-v3", 1, false, &fixtures[0]);
        load_half(argv[1], "axis-runtime-v3", 1, true, &fixtures[0]);
        for (unsigned i = 0; i < 7; ++i) {
            load_half(argv[1], "axis-boundaries-v1", i, false, &fixtures[i + 1]);
            load_half(argv[1], "axis-boundaries-v1", i, true, &fixtures[i + 1]);
        }
        for (unsigned i = 0; i < 8; ++i) {
            fixture_modes(&fixtures[i]);
        }
        restored_suffix(fixtures);
        puts("AXIS_ORIGINAL_PAIRS natural1 conditioned7 mapped_native_conditioned all4_host_modes "
             "sticky_flags restore_interleave passed");
    }
    assert(!fesetenv(&original));
    puts("AXIS_NATIVE_BOUNDARIES actual_KiGame three_owners isolation stage null signed_Z overflow "
         "individual_conversion passed AI_inactive");
    return 0;
}
