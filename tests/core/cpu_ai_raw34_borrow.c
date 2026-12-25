/* Private context/forwarding component; raw34 below is a SOURCE-CONDITIONED
 * external fixture, not an automatic Game/visual/action/active group alias.
 * Append-only transient contexts are compiled with their matching private header.
 * Game/state69 layout and immutable matching archive owners remain unchanged. */
#ifndef NATIVE_SOURCE
#define NATIVE_SOURCE "../../core/ai/cpu_ai_native.c"
#endif
#include "checkpoint_version.h"
#include NATIVE_SOURCE
#include <stdio.h>
#include <limits.h>

static KiGame g, before, expected, restored;

static void put32(uint8_t *b, uint32_t v) {
    for (unsigned i = 0; i < 4; ++i) {
        b[i] = (uint8_t)(v >> (8 * i));
    }
}

static int32_t signed32(uint32_t v) {
    int32_t s;
    memcpy(&s, &v, 4);
    return s;
}

static void init(KiGame *game, unsigned self) {
    memset(game, 0, sizeof(*game));
    assert(ki_game_reset_players(game, self ? KI_CHARACTER_FULGORE : KI_CHARACTER_EYEDOL,
                                 self ? KI_CHARACTER_EYEDOL : KI_CHARACTER_FULGORE, 0));
    game->simulation.stage = 0;
    game->simulation.separation_distance_q8 = 0x10000;
    memset(game->cpu_ai_output, 0xa5, sizeof(game->cpu_ai_output));
    for (unsigned i = 0; i < 2; ++i) {
        game->combat.players[i].flags = 0;
        game->combat.vitals[i].life_q8 = 0x7000;
        game->combat.vitals[i].second_bar = 0;
        game->combat.vitals[i].danger = 0;
        game->combat.ai_actors[i].history_cursor = 0;
    }
    game->cpu_ai_globals.difficulty.effective_level = 13;
    game->cpu_ai_globals.opponent_size = 0xa5;
    game->cpu_ai_globals.global_danger = 0xa5;
    game->cpu_ai_globals.selection_latch[0] = 0xa5;
    put32(game->cpu_ai_state.records[self].bytes, 0x88082b4e);
    game->cpu_ai_state.records[self].bytes[4] = 13;
    game->cpu_ai_state.records[self].bytes[5] = 7;
    game->combat.ai_actors[self].hint = (KiCpuAiHint){17, 0, 5};
    game->combat.players[self].script = 0x8807cdd6;
    game->combat.players[self].group = 0x12340020; /* Deliberately contradictory. */
    game->simulation.fighters[self].action_group = 99;
    game->simulation.fighters[self].motion_group = 1;
    game->combat.base_group[self] = 37;
    game->animation[self].group = 0;
}

typedef struct {
    KiGame *game;
    unsigned self, calls;
    uint32_t raw[2];
    uint8_t initial_delay;
    bool fail;
} Borrow;

static bool borrow(void *opaque, unsigned slot, uint8_t *raw) {
    Borrow *b = opaque;
    assert(slot == b->self && slot < 2 && raw);
    ++b->calls;
    assert(b->game->cpu_ai_globals.opponent_size == 11); /* EFA8/EFB0 beforeEFC4. */
    assert(b->game->combat.players[slot].script == 0x8807cdd6);
    assert(b->game->combat.ai_actors[slot].hint.delay == b->initial_delay);
    assert(b->game->combat.ai_actors[slot].hint.cooldown == 5); /* no F02C yet */
    *raw = b->fail ? 32 : (uint8_t)b->raw[slot];
    return !b->fail;
}

typedef struct {
    bool ran;
    KiCpuAiInterruptEvent event;
    uint32_t source, read;
    KiCpuAiEngineResult engine;
} Result;

static Result run(KiGame *game, unsigned self, unsigned route, Borrow *b, bool supplied) {
    KiCpuAiNativeGameContext boundary = {.game = game,
                                         .self_slot = self,
                                         .read_group_34 = supplied ? borrow : NULL,
                                         .group_read_context = b};
    if (route == 2) {
        KiCpuAiNativeEngineContext c = {.boundary = boundary};
        KiCpuAiEngineResult e = ki_cpu_ai_native_engine_game(&c);
        return (Result){
            .ran = true, .source = e.source_address, .read = e.read_address, .engine = e};
    }
    KiCpuAiNativeResult result;
    if (route == 1) {
        result = ki_cpu_ai_native_begin_game(&boundary);
    } else {
        KiCpuAiEntryGlobals entry = {.global_danger = &game->cpu_ai_globals.global_danger,
                                     .selection_latch = &game->cpu_ai_globals.selection_latch[0]};
        KiCpuAiInterruptGlobals interrupt = {.effective_level = 13,
                                             .opponent_size = &game->cpu_ai_globals.opponent_size};
        KiCpuAiNativeContext c = {.combat = &game->combat,
                                  .simulation = &game->simulation,
                                  .state = &game->cpu_ai_state,
                                  .output14 = game->cpu_ai_output,
                                  .entry_globals = &entry,
                                  .interrupt_globals = &interrupt,
                                  .self_slot = self,
                                  .read_group_34 = supplied ? borrow : NULL,
                                  .group_read_context = b};
        result = ki_cpu_ai_native_begin(&c);
    }
    return (Result){.ran = result.interruption_ran,
                    .event = result.interruption.event,
                    .source = result.interruption.source_address,
                    .read = result.interruption.read_address};
}

static void exact_game(unsigned self, bool clear, bool continued) {
    expected = before;
    expected.cpu_ai_state = g.cpu_ai_state;
    for (unsigned i = 0; i < 4; ++i) {
        expected.cpu_ai_output[self * 4 + i] = 0;
    }
    expected.cpu_ai_output[8 + self * 4] = expected.cpu_ai_output[9 + self * 4] = 0;
    expected.cpu_ai_globals.global_danger = 0;
    expected.cpu_ai_globals.selection_latch[0] = 0;
    expected.cpu_ai_globals.opponent_size = 11;
    expected.combat.ai_actors[self].history_cursor = 1;
    if (continued) {
        expected.combat.ai_actors[self].hint.cooldown = 4;
    }
    if (clear) {
        expected.combat.players[self].script = 0;
    }
    assert(!memcmp(&g, &expected, sizeof(g)));
}

static void corpus(const char *path) {
    FILE *f = fopen(path, "r");
    assert(f);
    unsigned self, life, d7, e4, flags, clear;
    uint32_t group, distance;
    unsigned count = 0;
    while (fscanf(f, "%u%u%u%u%u%u%u%u", &self, &group, &life, &d7, &e4, &flags, &distance,
                  &clear) == 8) {
        for (unsigned route = 0; route < 3; ++route) {
            init(&g, self);
            g.combat.vitals[self].life_q8 = life;
            g.combat.vitals[self].danger = e4;
            g.combat.ai_actors[self].hint.delay = (uint8_t)d7;
            g.combat.players[1 - self].flags = flags;
            g.simulation.separation_distance_q8 = signed32(distance);
            /* Prove callback, rather than native group/visual/base proxies, decides. */
            g.combat.players[self].group = (group & 255) == 32 ? 0 : 32;
            Borrow b = {.game = &g,
                        .self = self,
                        .raw = {group ^ 255, group ^ 255},
                        .initial_delay = (uint8_t)d7};
            b.raw[self] = group;
            before = g;
            Result r = run(&g, self, route, &b, true);
            assert(b.calls == 1 && r.ran && !r.read);
            if (route < 2) {
                assert(r.event ==
                           (clear ? KI_CPU_AI_INTERRUPT_RETURN : KI_CPU_AI_INTERRUPT_TIMED) &&
                       r.source == (clear ? 0x8800eb98u : 0x8800f3c8u));
            } else {
                assert(r.engine.event == KI_CPU_AI_ENGINE_RETURN &&
                       r.engine.stage ==
                           (clear ? KI_CPU_AI_ENGINE_INTERRUPT : KI_CPU_AI_ENGINE_TIMED) &&
                       r.source == (clear ? 0x8800eb98u : 0x8800f3ecu));
            }
            exact_game(self, clear != 0, !clear);
        }
        ++count;
    }
    assert(feof(f) && count == 1744);
    fclose(f);
    printf("original raw34 gate:%u x3 native routes\n", count);
}

static void missing_and_skip(void) {
    for (unsigned self = 0; self < 2; ++self) {
        for (unsigned route = 0; route < 3; ++route) {
            for (unsigned mode = 0; mode < 2; ++mode) {
                init(&g, self);
                Borrow b = {.game = &g, .self = self, .raw = {32, 32}, .fail = true};
                before = g;
                Result r = run(&g, self, route, &b, mode != 0);
                assert(r.ran && r.source == 0x8800efc4u && r.read == 0x8808bc34u + self * 256 &&
                       b.calls == (mode ? 1u : 0u));
                if (route < 2) {
                    assert(r.event == KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ);
                } else {
                    assert(r.engine.event == KI_CPU_AI_ENGINE_UNSUPPORTED &&
                           r.engine.stage == KI_CPU_AI_ENGINE_INTERRUPT &&
                           r.engine.stage_status == KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ);
                }
                exact_game(self, false, false);
            }
            for (unsigned early = 0; early < 4; ++early) {
                init(&g, self);
                Borrow b = {.game = &g, .self = self, .raw = {32, 32}, .fail = true};
                if (early == 0) {
                    g.simulation.fighters[self].character = KI_CHARACTER_COMBO;
                }
                if (early == 1) {
                    g.combat.vitals[self].life_q8 = 0;
                }
                if (early == 2) {
                    g.combat.commands[self].finish = 1;
                }
                if (early == 3) {
                    g.combat.players[self].flags = 0x10;
                    g.combat.players[self].command_gate = 9;
                }
                Result r = run(&g, self, route, &b, true);
                assert(!b.calls && r.source != 0x8800efc4u);
                if (early == 0) {
                    assert(g.cpu_ai_globals.opponent_size == 11);
                }
                if (early == 1 || early == 2) {
                    assert(g.cpu_ai_globals.opponent_size == 0xa5);
                }
            }
        }
    }
}

static bool reject_size(void *context, uint32_t address, uint8_t *value) {
    unsigned *reads = context;
    ++*reads;
    assert(address == 0x88033eb2u);
    *value = 0xff;
    return false;
}

static void reached_size_failures(void) {
    for (unsigned self = 0; self < 2; ++self) {
        init(&g, self);
        Borrow b = {.game = &g, .self = self, .raw = {32, 32}};
        KiCpuAiVmActor actors[2] = {{0}, {0}};
        actors[self].character = 11;
        actors[self].life = 0x7000;
        actors[1 - self].character = 6;
        unsigned reads = 0;
        KiCpuAiInterruptGlobals extra = {.opponent_size = &g.cpu_ai_globals.opponent_size};
        KiCpuAiInterruptContext c = {.state = &g.cpu_ai_state,
                                     .output = g.cpu_ai_output,
                                     .actors = actors,
                                     .self_slot = self,
                                     .read_byte = reject_size,
                                     .read_context = &reads,
                                     .interrupt_globals = &extra,
                                     .read_group_34 = borrow,
                                     .group_read_context = &b};
        before = g;
        KiCpuAiInterruptResult r = ki_cpu_ai_interrupt_evaluate(&c);
        assert(r.event == KI_CPU_AI_INTERRUPT_UNSUPPORTED_READ && r.source_address == 0x8800efa8u &&
               r.read_address == 0x88033eb2u && reads == 1 && !b.calls &&
               !memcmp(&g, &before, sizeof(g)));
        KiCpuAiEntryGlobals entry = {.global_danger = &g.cpu_ai_globals.global_danger,
                                     .selection_latch = &g.cpu_ai_globals.selection_latch[0]};
        KiCpuAiNativeContext native = {.combat = &g.combat,
                                       .simulation = &g.simulation,
                                       .state = &g.cpu_ai_state,
                                       .output14 = g.cpu_ai_output,
                                       .entry_globals = &entry,
                                       .self_slot = self,
                                       .read_group_34 = borrow,
                                       .group_read_context = &b};
        KiCpuAiNativeResult n = ki_cpu_ai_native_begin(&native);
        assert(n.interruption_ran &&
               n.interruption.event == KI_CPU_AI_INTERRUPT_UNSUPPORTED_CONTEXT &&
               n.interruption.source_address == 0x8800efb0u && !b.calls &&
               g.cpu_ai_globals.opponent_size == 0xa5);
    }
}

static void restore(void) {
    uint8_t wire[KI_GAME_STATE_CAPACITY], post[KI_GAME_STATE_CAPACITY],
        again[KI_GAME_STATE_CAPACITY];
    for (unsigned self = 0; self < 2; ++self) {
        for (unsigned route = 0; route < 3; ++route) {
            for (unsigned failure = 0; failure < 2; ++failure) {
                init(&g, self);
                Borrow b = {.game = &g,
                            .self = self,
                            .raw = {0xabcd0020, 0xabcd0020},
                            .fail = failure != 0};
                g.combat.vitals[self].life_q8 = 0x7800;
                assert(ki_game_save(&g, wire, sizeof(wire)) == 94912 &&
                       wire[4] == CHECKPOINT_VERSION);
                Result r = run(&g, self, route, &b, true);
                assert(b.calls == 1);
                assert(ki_game_save(&g, post, sizeof(post)) == 94912);
                init(&restored, self);
                assert(ki_game_load(&restored, wire, 94912));
                assert(ki_game_save(&restored, again, sizeof(again)) == 94912 &&
                       !memcmp(wire, again, 94912));
                Borrow rebound = {.game = &restored,
                                  .self = self,
                                  .raw = {0xabcd0020, 0xabcd0020},
                                  .fail = failure != 0};
                Result replay = run(&restored, self, route, &rebound, true);
                assert(rebound.calls == 1 && b.calls == 1 && replay.source == r.source &&
                       replay.read == r.read);
                assert(ki_game_save(&restored, again, sizeof(again)) == 94912 &&
                       !memcmp(post, again, 94912));
                /* Missing external dependency stays missing after codec; no pointer saved. */
                init(&restored, self);
                assert(ki_game_load(&restored, wire, 94912));
                replay = run(&restored, self, route, &rebound, false);
                assert(replay.source == 0x8800efc4u && rebound.calls == 1);
            }
        }
    }
}

int main(int argc, char **argv) {
    assert(argc == 2);
    corpus(argv[1]);
    missing_and_skip();
    reached_size_failures();
    restore();
    puts("private late raw34 borrow PASS");
    return 0;
}
