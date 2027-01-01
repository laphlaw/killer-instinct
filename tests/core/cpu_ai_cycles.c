/* Transient source observations and test-only initial-clock-conditioned draws.
 * Reuse the accepted canonical owner mapper, not another actor/state fixture. */
#define main cpu_ai_native_engine_regression_main
#include "cpu_ai_native_engine.c"
#undef main
#include <stdlib.h>
#include "core/ai/cpu_ai_frame.h"

static void frame_window(void) {
    KiCpuAiFrameWindow result = {.gate = 1};
    KiCpuAiTimerWindow timer = {0, 10, 58};
    assert(!ki_cpu_ai_frame_window(NULL, 0, 1500000, 1510000, 1680000, 1, timer));
    assert(!ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, 1680000, 1,
                                   (KiCpuAiTimerWindow){10, 9, 0}));
    assert(!ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, 1680000, 1,
                                   (KiCpuAiTimerWindow){0, 10, 60}));
    assert(!ki_cpu_ai_frame_window(&result, 0, 1500000, 1666700, 1680000, 1, timer));
    assert(!ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, 1666700, 1, timer));
    assert(!ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, 1695400, 1, timer));
    assert(!ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, UINT64_MAX, 1, timer));
    assert(!ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, 1620000, 1,
                                   (KiCpuAiTimerWindow){0, 50000, 0}));
    assert(result.gate == 1);
    assert(ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, 1680000, 1, timer));
    assert(result.gate == 1680302 && result.service_in_work && !result.service_in_wait);
    assert(result.rollover && result.timer.tick == 59 && result.flip == 0);
    assert(result.timer.earliest == 2 * 0xcb735u + 30 && result.timer.latest == 2 * 0xcb735u + 138);
    assert(ki_cpu_ai_frame_window(&result, 0, 1500000, 1510000, 1620000, 1, timer));
    assert(result.gate == 1620000 && !result.service_in_work && result.service_in_wait);
    assert(result.rollover && result.timer.tick == 59 &&
           result.timer.latest - result.timer.earliest <= 12);

    /* One timer service in work and another in the wait. Both extremes
     * must land on the six-cycle poll lattice after the second service. */
    timer = (KiCpuAiTimerWindow){50000, 50010, 0};
    assert(!ki_cpu_ai_frame_window_bounded(&result, 0, 1695456, 1700000, 1800000, 1, timer, 29));
    assert(!ki_cpu_ai_frame_window_bounded(&result, 0, 1695456, 1700000, 1800000, 1, timer, 129));
    for (unsigned limit = 30; limit <= 128; ++limit) {
        assert(
            ki_cpu_ai_frame_window_bounded(&result, 0, 1695456, 1700000, 1800000, 1, timer, limit));
        assert(result.service_in_work && result.service_in_wait && result.timer.tick == 2);
        uint64_t first = timer.earliest + 4 * 0xcb735u + 60;
        uint64_t last = timer.latest + 4 * 0xcb735u + limit + 30;
        assert(result.timer.earliest >= first && result.timer.earliest < first + 6);
        assert(result.timer.latest >= last && result.timer.latest < last + 6);
        assert((result.timer.earliest - result.gate) % 6 == 0);
        assert((result.timer.latest - result.gate) % 6 == 0);
    }
}

static void frame_advance(void) {
    const unsigned period = 2 * 0xcb735u;
    KiCpuAiFrameAdvance next = {0};
    KiCpuAiFrameWindow strict;
    KiCpuAiTimerWindow timer = {0, 2000, 58};
    uint64_t gate = period + 1000;
    assert(!ki_cpu_ai_frame_window_bounded(&strict, 0, 1500000, 1510000, gate, 0, timer, 64));
    assert(!ki_cpu_ai_frame_advance(NULL, 0, 1500000, 1510000, gate, 0, timer, 64));
    assert(!ki_cpu_ai_frame_advance(&next, 0, 1500000, period - 320, gate, 0, timer, 64));
    assert(!ki_cpu_ai_frame_advance(&next, 0, 1500000, 1510000, gate, 0, timer, 129));
    assert(!ki_cpu_ai_frame_advance(&next, 0, 1500000, 1510000, UINT64_MAX, 0, timer, 64));
    assert(!next.frame);
    for (unsigned second = 0; second < 60; second++) {
        timer.tick = second;
        assert(ki_cpu_ai_frame_advance(&next, 0, 1500000, 1510000, gate, 0, timer, 64));
        assert(next.gate_before == gate && next.gate_after == gate + 291 + 11 * (second == 58));
        assert(next.flip == 1 && next.timer.tick == (second + 1) % 60);
        assert(next.timer.earliest == period + 30 && next.timer.latest == period + 2064);
        for (unsigned at = 0; at <= 2000; at++) {
            KiCpuAiTimerWindow point = {at, at, second};
            if (!ki_cpu_ai_frame_window_bounded(&strict, 0, 1500000, 1510000, gate, 0, point, 64)) {
                assert(at >= 680 && at <= 1320);
                continue;
            }
            assert(strict.frame == next.frame && strict.timer.earliest >= next.timer.earliest &&
                   strict.timer.latest <= next.timer.latest);
            assert(strict.gate == next.gate_before || strict.gate == next.gate_after);
        }
    }
    assert(ki_cpu_ai_frame_advance(&next, 0, 1500000, 1510000, 1680000, 0, timer, 64));
    assert(next.gate_before == next.gate_after && next.timer.tick == 0);
    /* A Compare deadline inside the gate guard may still yield an exact
     * following frame. Test every phase through the guard and rollover. */
    for (unsigned second = 58; second <= 59; ++second) {
        KiCpuAiTimerWindow span = {679, 1321, second};
        KiCpuAiFrameAdvance both;
        assert(ki_cpu_ai_frame_advance(&both, 0, 1500000, 1510000, gate, 0, span, 64));
        for (unsigned sample = 680; sample <= 1320; ++sample) {
            KiCpuAiTimerWindow point = {sample, sample, second};
            assert(
                !ki_cpu_ai_frame_window_bounded(&strict, 0, 1500000, 1510000, gate, 0, point, 64));
            assert(ki_cpu_ai_frame_advance(&next, 0, 1500000, 1510000, gate, 0, point, 64));
            assert(next.frame == both.frame && next.flip == both.flip);
            assert(next.gate_before == gate && next.gate_after == gate + 291 + 11 * (second == 58));
            assert(next.timer.earliest == sample + period + 30 &&
                   next.timer.latest == sample + period + 64);
            assert(next.timer.tick == (second + 1) % 60);
            assert(!ki_cpu_ai_frame_advance(&next, 0, 1500000, gate - 320, gate, 0, point, 64));
        }
    }
}

static void frame_boundary(void) {
    assert(!ki_cpu_ai_extra_pass(0xcefff, 0));
    assert(ki_cpu_ai_extra_pass(0xcf000, 0));
    assert(ki_cpu_ai_extra_pass(0xcefff, UINT32_MAX));
    assert(ki_cpu_ai_extra_pass(0x7fffffff, 0));
    assert(!ki_cpu_ai_extra_pass(0x80000000, 0));
    assert(!ki_cpu_ai_extra_pass(0, 1));
    KiCpuAiFrame next = {.stamp = 42};
    assert(!ki_cpu_ai_frame_wait(&next, 0, UINT64_MAX, 0, 0, 0, 0));
    assert(!ki_cpu_ai_frame_wait(&next, 1, 100000, 0, 0, 0, 0));
    assert(!ki_cpu_ai_frame_wait(&next, 0, 100000, 0, 0, 100001, 0));
    assert(!ki_cpu_ai_frame_wait(&next, 0, 100000, 0, 0, 1000, 58));
    assert(!ki_cpu_ai_frame_wait(&next, 0, 100000, 0, 0, 1000, 60));
    assert(!ki_cpu_ai_frame_wait(&next, 0, 100000, 0, 0, 1695456 - 2 * 0xcb735u, 0));
    assert(next.stamp == 42);
    KiCpuAiFrame rollover;
    assert(ki_cpu_ai_frame_predict(&rollover, 0x22a9, 0x76c2ce25, 0x3b5ee9c1, 0, 0x76b67e01, 58));
    assert(rollover.timer_rollover && rollover.timer_tick == 59 &&
           rollover.timer_sample == 0x76cfec8d);
    assert(rollover.polls == 0x380f1 && rollover.ready_cycles == 0x76d7d506 &&
           rollover.frame_cycles == 0x76d7d510 && rollover.stamp == 0x3b6bd933);
    assert(ki_cpu_ai_frame_predict(&rollover, 0, 100000, 0, 0xff, 50000, 58));
    assert(!rollover.timer_rollover && !rollover.timer_in_wait && rollover.timer_tick == 58);
    assert(ki_cpu_ai_frame_wait(&next, 0, 100000, 0, 0xfe, 1000, 59));
    assert(next.flip == 0xff && next.timer_in_wait && next.timer_tick == 0);
    assert(next.ready_cycles > 1695456 && next.ready_cycles <= 1695462);
    assert(next.frame_cycles == next.ready_cycles + 10 && next.stamp == next.frame_cycles / 2);
    assert(ki_cpu_ai_frame_wait(&next, 0, 100000, 0, 0xff, 50000, 1));
    assert(!next.timer_in_wait && next.timer_sample == 50000 && next.timer_tick == 1);
    assert(next.flip == 0xfe);
}

typedef struct {
    Random rng;
    KiCpuAiCycles cycles;
    KiCpuAiCyclesBlock spans[32];
    uint32_t reads[256];
    unsigned span_count, read_count;
    uint32_t fail_read;
    bool observe;
} CycleRun;

/* No recorded Count/result/caller stream is available to this callback. */
typedef struct {
    KiCpuAiCycles cycles;
    KiCpuAiCyclesBlock spans[32];
    unsigned span_count, draws;
    uint32_t state, counts[2], results[2];
    uint64_t first_total, epoch, totals[2];
} DerivedRun;

static void derived_require(const DerivedRun *run, bool condition, const char *reason) {
    if (!condition) {
        fprintf(stderr,
                "CYCLE_DERIVED_REJECT reason=%s draws=%u state=%08" PRIx32
                " before_rng_publication\n",
                reason, run->draws, run->state);
        abort(); /* Test failure, never a production RNG fallback value. */
    }
}

static void derived_block(void *opaque, KiCpuAiCyclesBlock block) {
    DerivedRun *run = opaque;
    derived_require(run, run->span_count < sizeof(run->spans) / sizeof(*run->spans),
                    "block-capacity");
    run->spans[run->span_count++] = block;
}

static uint32_t derived_random(void *opaque) {
    DerivedRun *run = opaque;
    derived_require(run, run->draws < 2, "unexpected-third-draw");
    uint64_t total = run->first_total;
    if (!run->draws) {
        derived_require(run, run->cycles.status == KI_CPU_AI_CYCLES_IDLE, "initial-observer-state");
    } else {
        derived_require(run,
                        run->cycles.status == KI_CPU_AI_CYCLES_ACTIVE &&
                            run->cycles.next_pc == 0x88005bdcu,
                        "unmodelled-timing");
        ki_cpu_ai_cycles_finish(&run->cycles, 0x88005bdcu);
        derived_require(run, run->cycles.status == KI_CPU_AI_CYCLES_COMPLETE, "incomplete-timing");
        /* Named original DRC sample→return tail6 and helper→sample prefix7.
         * The middle is produced by actual native branch observations now. */
        derived_require(run,
                        UINT64_MAX - total >= 13u &&
                            run->cycles.elapsed_cycles <= UINT64_MAX - total - 13u,
                        "cycle-overflow");
        total += 6u + run->cycles.elapsed_cycles + 7u;
    }
    derived_require(run, total >= run->epoch, "invalid-epoch");
    uint32_t count = (uint32_t)((total - run->epoch) >> 1);
    unsigned index = run->draws;
    /* Every admission above precedes shared RNG mutation or returned result. */
    uint32_t value = ki_cpu_ai_random_advance(&run->state, count);
    run->totals[index] = total;
    run->counts[index] = count;
    run->results[index] = value;
    ++run->draws;
    if (!index) {
        ki_cpu_ai_cycles_begin(&run->cycles, 0x8800f2ecu);
    }
    printf("CYCLE_DERIVED_DRAW index=%u total=%" PRIX64 " epoch=%" PRIX64 " count=%08" PRIX32
           " result=%08" PRIX32 " middle=%" PRIX64 "\n",
           index, total, run->epoch, count, value, run->cycles.elapsed_cycles);
    fflush(stdout);
    return value;
}

static void derive_initialize(DerivedRun *run, uint32_t state) {
    *run = (DerivedRun){
        .state = state, .first_total = UINT64_C(0x7eb9be96), .epoch = UINT64_C(0x22a9)};
    run->cycles.observe = derived_block;
    run->cycles.context = run;
}

static void record_block(void *opaque, KiCpuAiCyclesBlock block) {
    CycleRun *run = opaque;
    assert(run->span_count < sizeof(run->spans) / sizeof(*run->spans));
    run->spans[run->span_count++] = block;
}

static uint32_t observed_random(void *opaque) {
    CycleRun *run = opaque;
    /* Observation lifecycle does not invent a random callback failure value. */
    if (run->observe && run->rng.index == 1) {
        ki_cpu_ai_cycles_finish(&run->cycles, 0x88005bdcu);
    }
    uint32_t value = recorded_random(&run->rng);
    if (run->observe && run->rng.index == 1) {
        ki_cpu_ai_cycles_begin(&run->cycles, 0x8800f2ecu);
    }
    return value;
}

static bool observed_reader(void *opaque, uint32_t address, uint8_t *value) {
    CycleRun *run = opaque;
    assert(run->read_count < sizeof(run->reads) / sizeof(*run->reads));
    run->reads[run->read_count++] = address;
    return address != run->fail_read && ki_cpu_ai_data_read_byte(NULL, address, value);
}

static void cycle_run(CycleRun *run, const Random *rng, bool enabled) {
    memset(run, 0, sizeof(*run));
    run->rng = *rng;
    run->observe = enabled;
    run->cycles.observe = record_block;
    run->cycles.context = run;
}

#include "cpu_ai_cycle_fixture.h"

static void native_case(const char *pre, const char *post, const char *counts) {
    Random initial;
    KiGame before;
    KiCpuAiNativeEngineContext initial_ctx = original_case(&before, &initial, pre, counts);
    KiGame games[2] = {before, before};
    CycleRun runs[2];
    KiCpuAiNativeDecisionResult results[2];
    uint8_t checkpoints[2][KI_GAME_STATE_CAPACITY];
    size_t sizes[2];
    for (unsigned observed = 0; observed < 2; ++observed) {
        cycle_run(&runs[observed], &initial, observed != 0);
        KiCpuAiNativeEngineContext ctx = initial_ctx;
        ctx.boundary.game = &games[observed];
        ctx.boundary.random = observed_random;
        ctx.boundary.random_context = &runs[observed];
        ctx.cycles = observed ? &runs[observed].cycles : NULL;
        results[observed] = ki_cpu_ai_native_decide_game(&ctx);
        sizes[observed] =
            ki_game_save(&games[observed], checkpoints[observed], sizeof(checkpoints[observed]));
        assert(sizes[observed] > 0 && runs[observed].rng.index == 2);
    }
    exact_decision(&results[0], &results[1]);
    /* The direct slot 1 capture returns at 0918. The TJ slot 0 case shares this entry time. */
    check_entry_clock(initial_ctx, initial.state, 0x7eb9bdd7, 0x7eb9beef, 0x7eb9bf9c, 2,
                      runs[0].rng.state, &games[0], &results[0].engine);
    exact_game(&games[0], &games[1]);
    assert(sizes[0] == sizes[1] && !memcmp(checkpoints[0], checkpoints[1], sizes[0]));
    assert(runs[0].rng.state == runs[1].rng.state && !runs[0].span_count);
    KiCpuAiCycles *cycles = &runs[1].cycles;
    assert(cycles->status == KI_CPU_AI_CYCLES_COMPLETE && cycles->elapsed_cycles == 76 &&
           cycles->next_pc == 0x88005bdcu && !cycles->failure_pc && cycles->blocks == 13);
    /* Test-only conditional arithmetic. The native RNG still used recorded Count.
     * Initial reference epoch/total are explicit, not independently produced. */
    uint64_t first_total = UINT64_C(0x7eb9be96), epoch = UINT64_C(0x22a9);
    uint64_t second_total = first_total + 6u + cycles->elapsed_cycles + 7u;
    uint32_t second_count = (uint32_t)((second_total - epoch) >> 1);
    assert(second_total == UINT64_C(0x7eb9beef) && second_count == UINT32_C(0x3f5cce23));
    assert(second_count == initial.draws[1].count);
    for (unsigned i = 0; i < runs[1].span_count; ++i) {
        KiCpuAiCyclesBlock block = runs[1].spans[i];
        printf("CYCLE_BLOCK %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n", block.first_pc,
               block.end_pc, block.next_pc);
    }
    KiGame derived_game = before;
    DerivedRun derived;
    derive_initialize(&derived, initial.state);
    /* Poison the original loaded transcript after its separate control ran.
     * The derived callback owns no pointer to it and must still succeed. */
    for (unsigned i = 0; i < MAX_DRAWS; ++i) {
        initial.draws[i] = (Draw){UINT32_C(0xdeadbeef), UINT32_C(0xabadcafe), 0};
    }
    KiCpuAiNativeEngineContext derived_ctx = initial_ctx;
    derived_ctx.boundary.game = &derived_game;
    derived_ctx.boundary.random = derived_random;
    derived_ctx.boundary.random_context = &derived;
    derived_ctx.cycles = &derived.cycles;
    KiCpuAiNativeDecisionResult derived_result = ki_cpu_ai_native_decide_game(&derived_ctx);
    /* Oracles are consulted only after both derived inputs drove the engine. */
    assert(derived.draws == 2 && derived.cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
    for (unsigned i = 0; i < derived.draws; ++i) {
        assert(derived.counts[i] == runs[0].rng.draws[i].count &&
               derived.results[i] == runs[0].rng.draws[i].result);
        assert(derived.counts[i] != initial.draws[i].count);
    }
    assert(derived.state == runs[0].rng.state && derived.cycles.elapsed_cycles == 76 &&
           derived.span_count == runs[1].span_count &&
           !memcmp(derived.spans, runs[1].spans, derived.span_count * sizeof(*derived.spans)));
    exact_game(&derived_game, &games[0]);
    exact_decision(&derived_result, &results[0]);
    uint8_t derived_checkpoint[KI_GAME_STATE_CAPACITY];
    size_t derived_size =
        ki_game_save(&derived_game, derived_checkpoint, sizeof(derived_checkpoint));
    assert(derived_size == sizes[0] && !memcmp(derived_checkpoint, checkpoints[0], derived_size));
    for (unsigned i = 0; i < derived.span_count; ++i) {
        KiCpuAiCyclesBlock block = derived.spans[i];
        printf("CYCLE_DERIVED_BLOCK %08" PRIx32 " %08" PRIx32 " %08" PRIx32 "\n", block.first_pc,
               block.end_pc, block.next_pc);
    }
    puts("CYCLE_DERIVED_CASE1 initial_clock_conditioned both_Counts_generated_during_call "
         "transcript_poisoned game_decision_codec_RNG_exact");
    original(pre, post, counts, NULL); /* Existing exact original POST owner assertion. */
    puts("CYCLE_NATIVE_CASE1 canonical_owners compiled_data middle76 helper5BDC "
         "identical_decisions_game_codec recorded_Count_only");
}

static void rejection_case(const char *pre, const char *counts, const char *mode) {
    KiGame game;
    Random reference;
    KiCpuAiNativeEngineContext ctx = original_case(&game, &reference, pre, counts);
    DerivedRun derived;
    derive_initialize(&derived, reference.state);
    ctx.boundary.random = derived_random;
    ctx.boundary.random_context = &derived;
    ctx.cycles = &derived.cycles;
    if (!strcmp(mode, "--reject-unmodelled")) {
        game.cpu_ai_state.selector.bytes[19u * 32u + 1u] = 0x10;
    } else {
        assert(!strcmp(mode, "--reject-third"));
    }
    (void)ki_cpu_ai_native_decide_game(&ctx);
    if (!strcmp(mode, "--reject-third")) {
        (void)derived_random(&derived);
    }
    derived_require(&derived, false, "expected-rejection-was-not-triggered");
}

/* Source-only branch variants use the real compiled immutable reader. Compare
 * every byte read and mutation with observation disabled in the same context. */
static void branch_cases(const char *pre, const char *counts) {
    for (unsigned kind = 0; kind < 7; ++kind) {
        Random initial;
        KiGame game;
        (void)original_case(&game, &initial, pre, counts);
        KiCpuAiVmRecord records[2] = {game.cpu_ai_state.records[1], game.cpu_ai_state.records[1]};
        KiCpuAiSelectorState states[2] = {game.cpu_ai_state.selector, game.cpu_ai_state.selector};
        KiCpuAiVmActor actors[2];
        CycleRun runs[2];
        KiCpuAiPolicyResult results[2];
        memset(actors, 0, sizeof(actors));
        for (unsigned enabled = 0; enabled < 2; ++enabled) {
            cycle_run(&runs[enabled], &initial, enabled != 0);
            actors[enabled].character = 8;
            actors[enabled].action_mask = 63;
            KiCpuAiVmActor opponent = {.character = 2};
            KiCpuAiVmGlobals globals = {.distance = kind == 1   ? 0x8fff
                                                    : kind == 2 ? 0x47ff
                                                                : 0xc000};
            if (kind == 3) {
                states[enabled].bytes[19u * 32u + 1u] = 0x10;
            }
            if (kind == 4) {
                actors[enabled].action_mask = 0;
            }
            if (kind == 5) {
                runs[enabled].fail_read = 0x88033ef6u;
            }
            if (kind == 6) {
                runs[enabled].fail_read = 0x88033dbcu;
            }
            KiCpuAiPolicyContext policy = {.record = &records[enabled],
                                           .self = &actors[enabled],
                                           .opponent = &opponent,
                                           .globals = &globals,
                                           .read_byte = observed_reader,
                                           .read_context = &runs[enabled],
                                           .random = observed_random,
                                           .random_context = &runs[enabled],
                                           .cycles = enabled ? &runs[enabled].cycles : NULL};
            results[enabled] = ki_cpu_ai_policy_category(&policy, word(records[enabled].bytes));
            if (results[enabled].status == KI_CPU_AI_POLICY_CATEGORY_READY) {
                KiCpuAiSelectorContext selector = {.record = &records[enabled],
                                                   .shared = &states[enabled],
                                                   .read_byte = observed_reader,
                                                   .read_context = &runs[enabled],
                                                   .random = observed_random,
                                                   .random_context = &runs[enabled],
                                                   .cycles =
                                                       enabled ? &runs[enabled].cycles : NULL};
                results[enabled] =
                    ki_cpu_ai_policy_accept(&selector, &actors[enabled], results[enabled].category,
                                            results[enabled].cooldown);
            }
        }
        assert(results[0].status == results[1].status &&
               results[0].category == results[1].category &&
               results[0].script_address == results[1].script_address &&
               results[0].source_address == results[1].source_address &&
               results[0].read_address == results[1].read_address);
        assert(!memcmp(&records[0], &records[1], sizeof(records[0])) &&
               !memcmp(&states[0], &states[1], sizeof(states[0])) &&
               !memcmp(&actors[0], &actors[1], sizeof(actors[0])));
        assert(runs[0].read_count == runs[1].read_count &&
               !memcmp(runs[0].reads, runs[1].reads, runs[0].read_count * sizeof(uint32_t)) &&
               runs[0].rng.index == runs[1].rng.index && runs[0].rng.state == runs[1].rng.state);
        KiCpuAiCycles *cycles = &runs[1].cycles;
        if (kind < 3) {
            assert(cycles->status == KI_CPU_AI_CYCLES_COMPLETE && cycles->next_pc == 0x88005bdcu);
            assert(cycles->elapsed_cycles == (kind == 0 ? 76u : kind == 1 ? 74u : 73u));
        } else {
            assert(cycles->status == KI_CPU_AI_CYCLES_INCOMPLETE);
            assert(cycles->failure_pc == (kind == 3   ? 0x8800f498u
                                          : kind == 4 ? 0x8800f368u
                                          : kind == 5 ? 0x8800f304u
                                                      : 0x8800f44cu));
        }
    }
    puts("CYCLE_SOURCE_BRANCHES category19_18_17 compiled_read_order preserved "
         "used_fallback_read_failures_explicit_incomplete");
}

static void diagnostics(void) {
    KiCpuAiCycles cycles = {0};
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f2ecu);
    ki_cpu_ai_cycles_span(&cycles, 0x8800f2ecu, 0x8800f314u, 0x8800f31cu);
    assert(cycles.elapsed_cycles == 10 && cycles.blocks == 1);
    ki_cpu_ai_cycles_finish(&cycles, 0x8800f314u); /* Wrong actual nextPC. */
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE && cycles.failure_pc == 0x8800f314u);
    ki_cpu_ai_cycles_finish(&cycles, 0x8800f31cu); /* Incomplete cannot become accepted. */
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE);
    cycles = (KiCpuAiCycles){.elapsed_cycles = UINT64_MAX};
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f2ecu);
    ki_cpu_ai_cycles_span(&cycles, 0x8800f2ecu, 0x8800f314u, 0x8800f31cu);
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE && cycles.elapsed_cycles == UINT64_MAX);
    cycles = (KiCpuAiCycles){0};
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f2ecu);
    ki_cpu_ai_cycles_span(&cycles, 0x8800f2ecu, 0x8800f314u, 0x8800f31cu);
    ki_cpu_ai_cycles_finish(&cycles, 0x8800f31cu);
    ki_cpu_ai_cycles_missing(&cycles, 0x8800f368u);
    assert(cycles.status == KI_CPU_AI_CYCLES_COMPLETE && cycles.elapsed_cycles == 10);
    ki_cpu_ai_cycles_begin(&cycles,
                           0x8800f400u); /* Completed window cannot masquerade as a new one. */
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE && cycles.failure_pc == 0x8800f400u &&
           cycles.elapsed_cycles == 10);
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f2ecu); /* Preserve the first incomplete cause. */
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE && cycles.failure_pc == 0x8800f400u);
    cycles = (KiCpuAiCycles){0};
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f2ecu);
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f400u);
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE && cycles.failure_pc == 0x8800f400u);
}

int main(int argc, char **argv) {
    assert(argc == 4 || argc == 5);
    if (argc == 5) {
        rejection_case(argv[1], argv[3], argv[4]);
    }
    frame_boundary();
    frame_window();
    frame_advance();
    diagnostics();
    native_case(argv[1], argv[2], argv[3]);
    branch_cases(argv[1], argv[3]);
    puts("CYCLE_OBSERVATION complete76 conditioned89 no_native_Count_provider AI_inactive");
    return 0;
}
