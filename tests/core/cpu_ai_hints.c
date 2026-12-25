/* Bounded original-v1.5d producer/consumer tests. Pass the pinned pass3
 * hint-runtime-v1/events.log as argv[1]. This is not a natural native CPU match,
 * full AI VM oracle, random-clock validation or live integration acceptance. */
#include "core/ai/cpu_ai.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    uint32_t value;
    unsigned calls;
} RecordedRandom;

static uint32_t recorded_random(void *context) {
    RecordedRandom *random = context;
    ++random->calls;
    return random->value;
}

/* These source-derived operand/remap/RNG checks predate the later natural
 * opcode60 witness in cpu_ai_adaptive_hint_loop.c; their scope stays separate. */
typedef struct {
    uint8_t before[8];
    KiCpuAiHints hints;
    KiCpuAiHint hint;
    uint8_t after[8];
} Opcode60State;

typedef struct {
    Opcode60State *state;
    Opcode60State before;
    uint32_t pc, draw, failed_address, reads[2];
    uint8_t operand;
    unsigned random_calls, read_calls;
    bool fail_read;
} Opcode60Input;

static const uint8_t opcode60_remap[11] = {0, 11, 13, 14, 15, 16, 20, 22, 23, 24, 25};

static uint32_t opcode60_random(void *context) {
    Opcode60Input *input = context;
    assert(!input->random_calls && !input->read_calls);
    assert(!memcmp(input->state, &input->before, sizeof(input->before)));
    ++input->random_calls;
    return input->draw;
}

static bool opcode60_read(void *context, uint32_t address, uint8_t *value) {
    Opcode60Input *input = context;
    /* This assertion also rejects operand-prefetch-before-RNG mutants. */
    assert(input->random_calls == 1 && input->read_calls < 2);
    assert(!memcmp(input->state, &input->before, sizeof(input->before)));
    input->reads[input->read_calls++] = address;
    if (input->fail_read && address == input->failed_address) {
        return false;
    }
    if (address == input->pc + 2u) {
        *value = input->operand;
        return true;
    }
    assert(input->operand < 11 && address == 0x880353d3u + input->operand);
    *value = opcode60_remap[input->operand];
    return true;
}

static Opcode60Input opcode60_input(Opcode60State *state, uint8_t operand, uint32_t draw) {
    memset(state, 0xa5, sizeof(*state));
    return (Opcode60Input){
        .state = state, .before = *state, .pc = 0x88040000u, .operand = operand, .draw = draw};
}

static KiCpuAiHintOpcode60Result opcode60_run(Opcode60Input *input) {
    return ki_cpu_ai_hint_opcode60(&input->state->hints, &input->state->hint, input->pc,
                                   opcode60_read, input, opcode60_random, input);
}

static void opcode60_complete(const Opcode60Input *input, KiCpuAiHintOpcode60Result result,
                              uint8_t category, bool published) {
    assert(result.status == KI_CPU_AI_HINT_OPCODE60_COMPLETE && result.published == published);
    assert(result.category == category && result.source_address == 0x880067a4u);
    assert(!result.read_address && input->random_calls == 1);
    assert(input->reads[0] == input->pc + 2u);
    assert(input->read_calls == (input->operand < 11 ? 2u : 1u));
    if (input->operand < 11) {
        assert(input->reads[1] == 0x880353d3u + input->operand);
    }
}

static void opcode60_source_boundaries(void) {
    Opcode60State state;
    /* All eleven original remap bytes, then direct indices on both sides of
     * action-dispatch's category40 exclusion. Missing operands1/3 are unread. */
    const uint8_t operands[] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 39, 40, 63};
    for (unsigned i = 0; i < sizeof(operands); ++i) {
        uint8_t raw = operands[i], category = raw < 11 ? opcode60_remap[raw] : raw;
        Opcode60Input input = opcode60_input(&state, raw, 100);
        state.hints.chance[category] = 100;
        state.hints.delay[category] = 9;
        input.before = state;
        Opcode60State expected = state;
        expected.hint.category = category;
        expected.hint.delay = 9;
        expected.hints.chance[category] = 123;
        expected.hints.delay[category] = 8;
        opcode60_complete(&input, opcode60_run(&input), category, true);
        assert(!memcmp(&state, &expected, sizeof(state))); /* Includes D8/guards. */
    }

    static const struct {
        uint8_t chance, delay;
        uint32_t draw;
        bool published;
        uint8_t new_chance, new_delay;
    } cases[] = {{0, 9, 0, true, 36, 8},           {100, 8, 100, true, 123, 7},
                 {100, 255, 101, false, 123, 255}, {254, 9, 255, false, 255, 9},
                 {254, 255, 254, true, 255, 224},  {255, 7, 0xffffffffu, true, 255, 7},
                 {0, 0, 0xffffff00u, true, 36, 0}, {255, 1, 123, true, 255, 1}};

    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        Opcode60Input input = opcode60_input(&state, 40, cases[i].draw);
        state.hints.chance[40] = cases[i].chance;
        state.hints.delay[40] = cases[i].delay;
        input.before = state;
        Opcode60State expected = state;
        expected.hints.chance[40] = cases[i].new_chance;
        expected.hints.delay[40] = cases[i].new_delay;
        if (cases[i].published) {
            expected.hint.category = 40;
            expected.hint.delay = cases[i].delay; /* OLD delay, overwriting A5. */
        }
        opcode60_complete(&input, opcode60_run(&input), 40, cases[i].published);
        assert(!memcmp(&state, &expected, sizeof(state)));
    }

    /* Exact unsigned address wrap, one draw, no remap for raw63. */
    Opcode60Input input = opcode60_input(&state, 63, 0);
    input.pc = 0xfffffffeu;
    opcode60_complete(&input, opcode60_run(&input), 63, true);
    assert(input.reads[0] == 0);

    input = opcode60_input(&state, 0, 0);
    KiCpuAiHintOpcode60Result result = ki_cpu_ai_hint_opcode60(&state.hints, &state.hint, input.pc,
                                                               opcode60_read, &input, NULL, NULL);
    assert(result.status == KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_RANDOM);
    assert(result.source_address == 0x880079bcu && !result.read_address && !result.published);
    assert(!input.random_calls && !input.read_calls);
    assert(!memcmp(&state, &input.before, sizeof(state)));

    input = opcode60_input(&state, 0, 0);
    result = ki_cpu_ai_hint_opcode60(&state.hints, &state.hint, input.pc, NULL, NULL,
                                     opcode60_random, &input);
    assert(result.status == KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_READ);
    assert(result.source_address == 0x880079c4u && result.read_address == input.pc + 2u);
    assert(!result.published && input.random_calls == 1 && !input.read_calls);
    assert(!memcmp(&state, &input.before, sizeof(state)));

    /* Fail operand or conditional remap read; prior draw cannot be undone. */
    for (unsigned stage = 0; stage < 2; ++stage) {
        input = opcode60_input(&state, 10, 0);
        input.fail_read = true;
        input.failed_address = stage ? 0x880353ddu : input.pc + 2u;
        result = opcode60_run(&input);
        assert(result.status == KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_READ);
        assert(result.source_address == (stage ? 0x880079e8u : 0x880079c4u));
        assert(result.read_address == input.failed_address && !result.published);
        assert(input.random_calls == 1 && input.read_calls == stage + 1u);
        assert(!memcmp(&state, &input.before, sizeof(state)));
    }
    const uint8_t unsupported[] = {64, 255};
    for (unsigned i = 0; i < sizeof(unsupported); ++i) {
        input = opcode60_input(&state, unsupported[i], 0);
        result = opcode60_run(&input);
        assert(result.status == KI_CPU_AI_HINT_OPCODE60_UNSUPPORTED_CATEGORY);
        assert(result.source_address == 0x880079f8u && !result.published);
        assert(result.category == unsupported[i]);
        assert(result.read_address == 0x8808a588u + unsupported[i]);
        assert(input.random_calls == 1 && input.read_calls == 1);
        assert(!memcmp(&state, &input.before, sizeof(state)));
    }
    puts("CPU_AI_OPCODE60 source_boundaries=passed natural_reference=absent continuation=67a4 "
         "live_bridge=absent");
}

static void source_boundaries(void) {
    KiCpuAiHints tables;
    KiCpuAiHintActor actors[2] = {{.character = 8}, {.character = 2}};
    RecordedRandom random = {70, 0};
    ki_cpu_ai_hints_initialize(&tables, 13);
    for (unsigned i = 0; i < 64; ++i) {
        assert(tables.chance[i] == 70 && tables.delay[i] == 46);
    }
    assert(sizeof(KiCpuAiHint) == 3 && sizeof(tables) == 128);

    /* Original guards reject before consuming RNG or mutating existing hints. */
    const uint8_t rejected[] = {0, 40, 63, 255};
    KiCpuAiHints original = tables;
    for (unsigned i = 0; i < sizeof(rejected); ++i) {
        assert(
            !ki_cpu_ai_hint_action(&tables, actors, 0, rejected[i], 0, recorded_random, &random));
    }
    assert(!ki_cpu_ai_hint_action(&tables, actors, 0, 32, 1, recorded_random, &random));
    assert(!ki_cpu_ai_hint_action(&tables, actors, 1, 32, 0, recorded_random, &random));
    assert(!random.calls && !memcmp(&tables, &original, sizeof(tables)));

    /* Inclusive chance comparison, old-delay publication, and independent D8. */
    actors[1].hint = (KiCpuAiHint){7, 99, 12};
    assert(ki_cpu_ai_hint_action(&tables, actors, 0, 32, 0, recorded_random, &random));
    assert(random.calls == 1 && actors[1].hint.category == 32);
    assert(actors[1].hint.delay == 46 && actors[1].hint.cooldown == 12);
    assert(tables.delay[32] == 41 && tables.chance[32] == 97);

    random.value = 98;
    assert(!ki_cpu_ai_hint_action(&tables, actors, 0, 32, 0, recorded_random, &random));
    assert(random.calls == 2 && tables.chance[32] == 120 && tables.delay[32] == 41);
    assert(actors[1].hint.category == 32 && actors[1].hint.delay == 46);

    /* Raw random word is masked; chance0 still accepts random byte0. */
    tables.chance[32] = 0;
    random.value = 0xffffff00u;
    assert(ki_cpu_ai_hint_action(&tables, actors, 0, 32, 0, recorded_random, &random));
    assert(tables.chance[32] == 36 && tables.delay[32] == 36);
    tables.chance[32] = 254;
    random.value = 255;
    assert(!ki_cpu_ai_hint_action(&tables, actors, 0, 32, 0, recorded_random, &random));
    assert(tables.chance[32] == 255);
    for (unsigned delay = 0; delay <= 8; ++delay) {
        tables.delay[32] = (uint8_t)delay;
        assert(ki_cpu_ai_hint_action(&tables, actors, 0, 32, 0, recorded_random, &random));
        assert(actors[1].hint.delay == delay);
        assert(tables.delay[32] == (delay == 8 ? 7 : delay));
        assert(tables.chance[32] == 255);
    }

    /* Swapped slot writes the other actor, never a per-character table. */
    actors[1].character = 8;
    assert(ki_cpu_ai_hint_action(&tables, actors, 1, 32, 0, recorded_random, &random));
    assert(actors[0].hint.category == 32 && actors[0].hint.delay == 7);

    /* Third producer always draws and emits, even when its category28 guards fail. */
    actors[0].character = 2;
    actors[0].danger = 1;
    actors[0].flags = 0xff;
    random = (RecordedRandom){0, 0};
    ki_cpu_ai_hint_reaction(actors, 0, 50, 0, recorded_random, &random);
    assert(random.calls == 1 && actors[1].hint.category == 0x28);
    assert(actors[1].hint.delay == 33 && actors[1].hint.cooldown == 12);
    assert(actors[0].flags == 0xef && actors[0].finish == 1);
    assert(actors[0].reaction == 1 && actors[0].stun_cooldown == 0xb4);
    for (unsigned guard = 0; guard < 5; ++guard) {
        actors[0].character = guard == 0 ? 11 : 2;
        actors[1].character = guard == 1 ? 11 : 8;
        actors[0].danger = guard == 2 ? 0 : 1;
        random.value = guard == 3 ? 1 : 0;
        ki_cpu_ai_hint_reaction(actors, 0, 13, guard == 4 ? 1 : 0, recorded_random, &random);
        assert(actors[1].hint.category == 0x27 && actors[1].hint.delay == 70);
    }
    assert(random.calls == 6);
    actors[0].character = actors[1].character = 8;
    actors[1].danger = 1;
    ki_cpu_ai_hint_reaction(actors, 1, 50, 0, recorded_random, &random);
    assert(actors[0].hint.category == 0x28 && actors[0].hint.delay == 33);

    /* Signed low halfword matters, not signed whole word or just nonzero. */
    KiCpuAiHint hint = {39, 1, 3};
    uint32_t cancel = 0x12348000;
    KiCpuAiHintDecision decision = ki_cpu_ai_hint_tick(&hint, &cancel, 1);
    assert(!decision.replace && hint.category == 39 && !hint.delay);
    assert(hint.cooldown == 2 && cancel == 0x12348000);
    hint = (KiCpuAiHint){39, 1, 3};
    cancel = 0x80000001;
    decision = ki_cpu_ai_hint_tick(&hint, &cancel, 1);
    assert(!decision.replace && hint.delay == 1 && hint.cooldown == 2);
    decision = ki_cpu_ai_hint_tick(&hint, &cancel, 0);
    assert(decision.replace && decision.category == 39 && !cancel);
    assert(!hint.category && !hint.delay && hint.cooldown == 250);
    hint = (KiCpuAiHint){39, 2, 250};
    decision = ki_cpu_ai_hint_tick(&hint, &cancel, 0);
    assert(!decision.replace && hint.delay == 1 && hint.cooldown == 249);
    decision = ki_cpu_ai_hint_tick(&hint, &cancel, 0);
    assert(decision.replace && hint.cooldown == 250); /* D8 cannot block expiry. */
    hint = (KiCpuAiHint){39, 0, 1};
    assert(!ki_cpu_ai_hint_tick(&hint, &cancel, 0).replace);
    assert(hint.category == 39 && !hint.cooldown);
    hint = (KiCpuAiHint){39, 2, 9};
    ki_cpu_ai_hint_reaction_tick(&hint, 0x10);
    ki_cpu_ai_hint_reaction_tick(&hint, 0x10);
    assert(hint.category == 39 && hint.delay == 1 && hint.cooldown == 9);
    ki_cpu_ai_hint_reaction_tick(&hint, 0x20);
    assert(!hint.category && !hint.delay && hint.cooldown == 9);
}

static void recorded_reference(const char *path) {
    FILE *input = fopen(path, "r");
    assert(input);
    KiCpuAiHints tables;
    KiCpuAiHintActor actors[2] = {{.character = 2}, {.character = 8}};
    RecordedRandom random = {0, 0};
    ki_cpu_ai_hints_initialize(&tables, 50);
    unsigned attempts = 0, sets = 0, done = 0, reaction_done = 0, ticks = 0, replaces = 0;
    unsigned source_slot = 0, last_clock = 0;
    bool published = false;
    KiCpuAiHintDecision decision = {false, 0};
    char line[1024];
    while (fgets(line, sizeof(line), input)) {
        unsigned clock, source, target, slot, descriptor, action, index, record, chance, draw,
            delay;
        unsigned caller, script, character, flags, context92, e4, category, oldhint, level;
        unsigned current, timer, cursor, cancel, context98;
        if (sscanf(line,
                   "ACTION_TRY clock=%X source=%X slot=%X descriptor=%X action=%X index=%X "
                   "record=%X chance=%X random=%X delay=%X",
                   &clock, &source, &slot, &descriptor, &action, &index, &record, &chance, &draw,
                   &delay) == 10) {
            assert(slot == 1 && source == 0x8808bd00 && descriptor == 0x8806ed64);
            assert(action == 32 && index == 32 && record == 0x8808a5a8);
            assert(tables.chance[index] == chance && tables.delay[index] == delay);
            random.value = draw;
            published = ki_cpu_ai_hint_action(&tables, actors, slot, (uint8_t)index, 0,
                                              recorded_random, &random);
            ++attempts;
        } else if (sscanf(line,
                          "ACTION_SET clock=%X source=%X target=%X index=%X olddelay=%X record=%X",
                          &clock, &source, &target, &index, &delay, &record) == 6) {
            assert(published && source == 0x8808bd00 && target == 0x8808bc00);
            assert(actors[0].hint.category == index && actors[0].hint.delay == delay);
            ++sets;
        } else if (sscanf(line, "ACTION_DONE clock=%X source=%X record=%X chance=%X delay=%X",
                          &clock, &source, &record, &chance, &delay) == 5) {
            assert(tables.chance[32] == chance && tables.delay[32] == delay);
            ++done;
        } else if (sscanf(line,
                          "REACTION_ENTER clock=%X source=%X caller=%X script=%X char=%X flags=%X "
                          "context92=%X e4=%X",
                          &clock, &source, &caller, &script, &character, &flags, &context92,
                          &e4) == 8) {
            assert(source == 0x8808bc00 && character == 2);
            source_slot = 0;
            actors[source_slot].character = (uint8_t)character;
            actors[source_slot].flags = (uint8_t)flags;
            actors[source_slot].danger = (uint8_t)e4;
        } else if (sscanf(line,
                          "REACTION_SET clock=%X source=%X target=%X category=%X oldhint=%X "
                          "olddelay=%X level=%X caller=%X",
                          &clock, &source, &target, &category, &oldhint, &delay, &level,
                          &caller) == 8) {
            assert(level == 50 && target == 0x8808bd00);
            assert(actors[1].hint.category == oldhint && actors[1].hint.delay == delay);
            /* Reaction RNG itself was not logged:0 is an explicitly supplied
             * branch-compatible input. At3D7 E4==0 makes category27 unconditional. */
            random.value = 0;
            ki_cpu_ai_hint_reaction(actors, source_slot, (uint8_t)level, 0, recorded_random,
                                    &random);
            assert(actors[1].hint.category == category);
        } else if (sscanf(line, "REACTION_DONE clock=%X source=%X target=%X category=%X delay=%X",
                          &clock, &source, &target, &category, &delay) == 5) {
            assert(actors[1].hint.category == category && actors[1].hint.delay == delay);
            ++reaction_done;
            last_clock = clock;
        } else if (sscanf(line,
                          "HINT_TICK clock=%X self=%X hint=%X delay=%X current=%X timer=%X "
                          "cursor=%X cancel=%X context98=%X",
                          &clock, &source, &category, &delay, &current, &timer, &cursor, &cancel,
                          &context98) == 9) {
            assert(source == 0x8808bd00 && clock == last_clock + 1);
            assert(actors[1].hint.category == category && actors[1].hint.delay == delay);
            uint32_t cancel_word = cancel;
            decision = ki_cpu_ai_hint_tick(&actors[1].hint, &cancel_word, context98);
            if (clock == 0x3f8) {
                assert(current == 1 && timer == 4 && cursor == 0x88082b66);
                assert(decision.replace && decision.category == 0x27);
                assert(!cancel_word && actors[1].hint.cooldown == 250);
            } else {
                assert(!decision.replace);
            }
            last_clock = clock;
            ++ticks;
        } else if (strstr(line, "REPLACE clock=3F8 ") == line) {
            assert(decision.replace && decision.category == 0x27);
            ++replaces;
        }
    }
    assert(!ferror(input));
    assert(fclose(input) == 0);
    assert(attempts == 2 && sets == 2 && done == 2 && reaction_done == 2);
    assert(ticks == 43 && replaces == 1 && random.calls == 4);
    puts("CPU_AI_HINTS_REFERENCE action_attempts=2 publications=2 reaction_publications=2 "
         "observed_timer_rows=43 replacements=1 passed");
}

int main(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: %s /absolute/hint-runtime-v1/events.log\n", argv[0]);
        return 2;
    }
    source_boundaries();
    opcode60_source_boundaries();
    recorded_reference(argv[1]);
    puts("CPU_AI_HINTS_RESULT source_boundaries=passed original_reference=passed "
         "integration=not_implemented");
    return 0;
}
