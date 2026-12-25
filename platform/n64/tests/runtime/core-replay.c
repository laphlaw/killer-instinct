/* Same source executes on host and VR4300. Input-only replay, no arcade state import. */
#include "core/game/game.h"
#include "core/game/demo.h"
#include "platform/n64/src/runtime/runtime.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef N64
#include <libdragon.h>
#define trace debugf
typedef int Oracle;
#else
#define trace printf
typedef FILE *Oracle;
#endif
#if defined(KI_CORE_VARIABLE_CHECK)
#define EXPECTED_FILE "/n4-variable-core-expected.bin"
static unsigned expected_stage;
#define EXPECTED_STAGE expected_stage
#elif defined(KI_CORE_FIXED_CHECK)
#define EXPECTED_FILE "/n4-fixed-core-expected.bin"
static unsigned expected_stage;
#define EXPECTED_STAGE expected_stage
#elif defined(KI_CORE_GYM_CHECK)
#ifndef KI_CORE_ROSTER_CHECK
#define KI_CORE_ROSTER_CHECK
#endif
#define EXPECTED_FILE "/n4-gym-core-expected.bin"
#define EXPECTED_STAGE 0
#elif defined(KI_CORE_CATWALK_CHECK)
#define EXPECTED_FILE "/n4-catwalk-core-expected.bin"
#define EXPECTED_STAGE 15
#elif defined(KI_CORE_ROSTER_CHECK)
#define EXPECTED_FILE "/n4-core-roster-expected.bin"
#define EXPECTED_STAGE 3
#else
#define EXPECTED_FILE "/core-replay-expected.bin"
#define EXPECTED_STAGE 3
#endif
static KiGame game;
static uint8_t actual[KI_GAME_STATE_CAPACITY], expected[KI_GAME_STATE_CAPACITY];

static uint32_t hash(const uint8_t *data, size_t size) {
    uint32_t h = 2166136261u;
    while (size--) {
        h = (h ^ *data++) * 16777619u;
    }
    return h;
}

static void reset(unsigned p1, unsigned p2) {
    assert(ki_game_reset_players(&game, p1, p2, 0));
#if defined(KI_CORE_FIXED_CHECK) || defined(KI_CORE_VARIABLE_CHECK)
    game.simulation.stage = expected_stage;
#elif defined(KI_CORE_GYM_CHECK)
    /* Match the existing Mac Boxing Gym setup; no imported simulation/actor state. */
    game.simulation.stage = 0;
#elif defined(KI_CORE_CATWALK_CHECK)
    game.simulation.stage = 15;
#endif
    assert(game.simulation.stage == EXPECTED_STAGE);
}

static size_t checkpoint(Oracle oracle, unsigned tick) {
    size_t size = ki_game_save(&game, actual, sizeof actual);
    assert(size);
#ifdef N64
    assert(dfs_read(expected, 1, size, oracle) == (int)size);
    if (memcmp(actual, expected, size)) {
        unsigned shown = 0;
        for (size_t i = 0; i < size && shown < 16; ++i) {
            if (actual[i] != expected[i]) {
                trace("CORE_DIFF tick=%u byte=%u host=%u n64=%u\n", tick, (unsigned)i, expected[i],
                      actual[i]);
                ++shown;
            }
        }
        assertf(false, "Cross-platform state differs at tick %u", tick);
    }
#else
    (void)tick;
    assert(fwrite(actual, 1, size, oracle) == size);
#endif
    return size;
}

static void step(const uint8_t *bank, unsigned tick) {
    KiInput input[2];
    demo_input(tick, 2, input);
    KiTickInput record = ki_n64_tick_record(&game, input);
    assert(ki_game_step(&game, bank, &record));
    assert(!game.combat.players[0].error && !game.combat.players[1].error && !game.effects.errors);
}

int main(int argc, char **argv) {
#ifdef N64
    (void)argc;
    (void)argv;
    debug_init_isviewer();
    timer_init();
    dfs_init(DFS_DEFAULT_LOCATION);
    assert_memory_expanded();
    int bytes;
    const uint8_t *bank = asset_load("rom:/hit-effects.bin", &bytes);
    Oracle oracle = dfs_open(EXPECTED_FILE);
    assert(oracle >= 0);
    /* Codec payload sizing uses a large local KiGame. This diagnostic has no
     * renderer/audio allocations; explicitly require ample unused heap/stack gap. */
    heap_stats_t heap;
    sys_get_heap_stats(&heap);
    assert(heap.free > 1024 * 1024);
#else
    assert(argc == 3);
    FILE *input = fopen(argv[1], "rb");
    assert(input);
    fseek(input, 0, SEEK_END);
    int bytes = (int)ftell(input);
    rewind(input);
    uint8_t *bank = malloc(bytes);
    assert(bank && fread(bank, 1, bytes, input) == (size_t)bytes);
    fclose(input);
    Oracle oracle = fopen(argv[2], "wb");
    assert(oracle);
#endif
    unsigned checkpoints = 0;
#if defined(KI_CORE_FIXED_CHECK) || defined(KI_CORE_VARIABLE_CHECK)
#ifdef KI_CORE_VARIABLE_CHECK
    const unsigned arenas[] = {4, 13, 2};
#else
    const unsigned arenas[] = {10, 12, 14, 1, 11};
#endif
    for (unsigned scenario = 0; scenario < sizeof arenas / sizeof *arenas; ++scenario) {
        expected_stage = arenas[scenario];
#endif
        reset(KI_CHARACTER_COMBO, KI_CHARACTER_FULGORE);
        for (unsigned tick = 0; tick <= 2160; ++tick) {
            if (tick % 60 == 0) {
                size_t size = checkpoint(oracle, tick);
#ifdef KI_CORE_VARIABLE_CHECK
                trace("CORE_VARIABLE_CHECK arena=%u tick=%u hash=%08lx exact=1 bytes=%u hits1=%u "
                      "hits2=%u\n",
                      expected_stage, tick, (unsigned long)hash(actual, size), (unsigned)size,
                      game.combat.players[0].hits, game.combat.players[1].hits);
#elif defined(KI_CORE_FIXED_CHECK)
            trace(
                "CORE_FIXED_CHECK arena=%u tick=%u hash=%08lx exact=1 bytes=%u hits1=%u hits2=%u\n",
                expected_stage, tick, (unsigned long)hash(actual, size), (unsigned)size,
                game.combat.players[0].hits, game.combat.players[1].hits);
#else
            trace("CORE_CHECK tick=%u hash=%08lx exact=1 bytes=%u hits1=%u hits2=%u\n", tick,
                  (unsigned long)hash(actual, size), (unsigned)size, game.combat.players[0].hits,
                  game.combat.players[1].hits);
#endif
                ++checkpoints;
            }
            if (tick == 2160) {
                break;
            }
            step(bank, tick);
        }
#if defined(KI_CORE_FIXED_CHECK) || defined(KI_CORE_VARIABLE_CHECK)
    }
#ifdef KI_CORE_VARIABLE_CHECK
    assert(checkpoints == 111);
    trace("CORE_VARIABLE_COMPLETE ticks=6480 scenarios=3 checkpoints=%u bytes=%u\n", checkpoints,
          (unsigned)ki_game_save(&game, NULL, 0));
#else
    assert(checkpoints == 185);
    trace("CORE_FIXED_COMPLETE ticks=10800 scenarios=5 checkpoints=%u bytes=%u\n", checkpoints,
          (unsigned)ki_game_save(&game, NULL, 0));
#endif
#elif defined(KI_CORE_ROSTER_CHECK)
    unsigned scenario = 0;
    for (unsigned character = 0; character < KI_CHARACTER_COUNT; ++character) {
        for (unsigned slot = 0; slot < 2; ++slot) {
            unsigned p1 = slot ? KI_CHARACTER_COMBO : character,
                     p2 = slot ? character : KI_CHARACTER_FULGORE;
            reset(p1, p2);
            trace("CORE_ROSTER_BEGIN scenario=%u character=%u slot=%u p1=%u p2=%u\n", scenario,
                  character, slot, p1, p2);
            for (unsigned tick = 0; tick <= 60; ++tick) {
                if (tick % 30 == 0) {
                    size_t size = checkpoint(oracle, tick);
                    trace("CORE_ROSTER_CHECK scenario=%u character=%u slot=%u tick=%u hash=%08lx "
                          "exact=1 bytes=%u hits1=%u hits2=%u\n",
                          scenario, character, slot, tick, (unsigned long)hash(actual, size),
                          (unsigned)size, game.combat.players[0].hits, game.combat.players[1].hits);
                    ++checkpoints;
                }
                if (tick == 60) {
                    break;
                }
                step(bank, tick);
            }
            ++scenario;
        }
    }
    assert(scenario == 22 && checkpoints == 103);
#ifdef KI_CORE_GYM_CHECK
    trace("CORE_GYM_COMPLETE ticks=3480 baseline_ticks=2160 scenarios=%u checkpoints=%u bytes=%u\n",
#else
    trace("CORE_ROSTER_COMPLETE ticks=3480 baseline_ticks=2160 scenarios=%u checkpoints=%u "
          "bytes=%u\n",
#endif
          scenario, checkpoints, (unsigned)ki_game_save(&game, NULL, 0));
#else
    trace("CORE_CHECK_COMPLETE ticks=2160 checkpoints=%u bytes=%u\n", checkpoints,
          (unsigned)ki_game_save(&game, NULL, 0));
#endif
#ifdef N64
    for (;;) {
    }
#else
    fclose(oracle);
    free(bank);
    return 0;
#endif
}
