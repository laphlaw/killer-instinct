/* Source-qualified actual native case2 charges; only the initial clock boundary
 * is supplied. Counts2/results drive the separate control and compare afterward. */
#define main cpu_ai_native_engine_regression_main
#include "cpu_ai_native_engine.c"
#undef main
#include "cpu_ai_cycle_fixture.h"

typedef struct {
    KiCpuAiCycles cycles;
    KiCpuAiCyclesBlock spans[2][64];
    unsigned blocks[2], draws;
    uint64_t first_total, epoch, totals[3], middle[2];
    uint32_t state, counts[3], results[3], initial_return;
    bool rejected;
    uint32_t missing_on_pc;
} Case2Clock;

typedef struct {
    Random rng;
    Case2Clock clock;
    bool observed;
} Case2Control;

static void case2_block(void *context, KiCpuAiCyclesBlock block) {
    Case2Clock *run = context;
    assert(run->draws >= 1 && run->draws <= 2);
    unsigned window = run->draws - 1;
    assert(run->blocks[window] < 64);
    run->spans[window][run->blocks[window]++] = block;
    if (block.first_pc == run->missing_on_pc) {
        ki_cpu_ai_cycles_missing(&run->cycles, block.first_pc);
    }
}

static void case2_init(Case2Clock *run, uint32_t shared, uint64_t total, uint64_t epoch) {
    *run = (Case2Clock){
        .state = shared, .first_total = total, .epoch = epoch, .initial_return = 0x8800f2ecu};
    run->cycles.observe = case2_block;
    run->cycles.context = run;
}

static bool case2_admit(Case2Clock *run, uint64_t *total, uint32_t *resume) {
    if (run->draws >= 3 || run->first_total < run->epoch) {
        return false;
    }
    *total = run->first_total;
    *resume = run->initial_return;
    if (!run->draws) {
        return run->cycles.status == KI_CPU_AI_CYCLES_IDLE;
    }
    unsigned window = run->draws - 1;
    if (run->cycles.status != KI_CPU_AI_CYCLES_ACTIVE || run->cycles.next_pc != 0x88005bdcu ||
        !run->blocks[window]) {
        return false;
    }
    ki_cpu_ai_cycles_finish(&run->cycles, 0x88005bdcu);
    if (run->cycles.status != KI_CPU_AI_CYCLES_COMPLETE) {
        return false;
    }
    uint64_t previous = run->totals[run->draws - 1], middle = run->cycles.elapsed_cycles;
    if (UINT64_MAX - previous < 13u || middle > UINT64_MAX - previous - 13u) {
        return false;
    }
    *total = previous + 6u + middle + 7u;
    run->middle[window] = middle;
    /* JAL + executed delay span ends at the actual source return boundary.
     * No caller transcript, expected second/third Count or cost lookup. */
    *resume = run->spans[window][run->blocks[window] - 1].end_pc;
    return true;
}

static void case2_after(Case2Clock *run, uint64_t total, uint32_t count, uint32_t value,
                        uint32_t resume) {
    unsigned index = run->draws++;
    run->totals[index] = total;
    run->counts[index] = count;
    run->results[index] = value;
    if (run->draws < 3) {
        run->cycles = (KiCpuAiCycles){.observe = case2_block, .context = run};
        ki_cpu_ai_cycles_begin(&run->cycles, resume);
    }
}

static bool case2_derived(void *context, uint32_t *value) {
    Case2Clock *run = context;
    uint64_t total;
    uint32_t resume;
    if (!case2_admit(run, &total, &resume)) {
        run->rejected = true;
        printf("C2_REJECT draws=%u state=%08" PRIx32 " before_rng_publication\n", run->draws,
               run->state);
        return false; /* No scratch result, legacy fallback, fake0 or retry. */
    }
    uint32_t count = (uint32_t)((total - run->epoch) >> 1);
    *value = ki_cpu_ai_random_advance(&run->state, count);
    case2_after(run, total, count, *value, resume);
    printf("C2_DERIVED_DRAW index=%u total=%" PRIX64 " epoch=%" PRIX64 " count=%08" PRIX32
           " result=%08" PRIX32 " middle=%" PRIu64 "\n",
           run->draws - 1, total, run->epoch, count, *value,
           run->draws > 1 ? run->middle[run->draws - 2] : 0);
    return true;
}

static uint32_t case2_control(void *context) {
    Case2Control *control = context;
    uint64_t total = 0;
    uint32_t resume = 0;
    if (control->observed) {
        assert(case2_admit(&control->clock, &total, &resume));
    }
    uint32_t result = recorded_random(&control->rng);
    if (control->observed) {
        case2_after(&control->clock, total, 0, result, resume);
    }
    return result;
}

static void case2_original_post(const KiGame *before, const KiGame *actual, const char *post_path) {
    KiGame expected = *before;
    FILE *post = fopen(post_path, "rb");
    assert(post);
    ram_bytes(post, 0x88089cc8u, &expected.cpu_ai_state, sizeof expected.cpu_ai_state);
    ram_bytes(post, 0x88087280u, expected.cpu_ai_output, sizeof expected.cpu_ai_output);
    expected.cpu_ai_globals.global_danger = (uint8_t)ram_value(post, 0x8808623cu, 1);
    expected.cpu_ai_globals.opponent_size = (uint8_t)ram_value(post, 0x88088518u, 1);
    ram_bytes(post, 0x88087b78u, expected.cpu_ai_globals.selection_latch, 4);
    uint8_t raw[2][256];
    ram_bytes(post, 0x8808bc00u, raw, sizeof raw);
    for (unsigned p = 0; p < 2; ++p) {
        const uint8_t *b = raw[p];
        KiFighter *f = &expected.simulation.fighters[p];
        f->facing = b[0x24] == 2 ? 1 : -1;
        f->motion_axis_x = signed_word(word(b + 0x74));
        f->motion_axis_z = signed_word(word(b + 0x78));
        expected.combat.commands[p].received_metadata = b[0x47];
        expected.combat.commands[p].queued_action = b[0xbf];
        expected.combat.ai_actors[p].history_cursor = b[0xd4];
        expected.combat.ai_actors[p].hint = (KiCpuAiHint){b[0xd6], b[0xd7], b[0xd8]};
        expected.combat.players[p].script = word(b + 0x20);
        expected.combat.cancels[p].mask = half(b + 0x60);
        expected.combat.cancels[p].pressed = half(b + 0x62);
    }
    assert(!fclose(post));
    exact_game(actual, &expected);
}

static void case2_actual(const char *pre, const char *post, const char *counts) {
    KiGame before;
    Random initial;
    KiCpuAiNativeEngineContext context = original_case(&before, &initial, pre, counts);
    assert(initial.count == 3);
    Case2Control controls[2];
    KiGame games[2] = {before, before};
    KiCpuAiNativeDecisionResult decisions[2];
    for (unsigned observed = 0; observed < 2; ++observed) {
        controls[observed] = (Case2Control){.rng = initial, .observed = observed != 0};
        case2_init(&controls[observed].clock, initial.state, UINT64_C(0x89bda41a),
                   UINT64_C(0x22a9));
        KiCpuAiNativeEngineContext call = context;
        call.boundary.game = &games[observed];
        call.boundary.random = case2_control;
        call.boundary.random_context = &controls[observed];
        call.cycles = observed ? &controls[observed].clock.cycles : NULL;
        decisions[observed] = ki_cpu_ai_native_decide_game(&call);
        assert(controls[observed].rng.index == 3);
    }
    exact_game(&games[0], &games[1]);
    exact_decision(&decisions[0], &decisions[1]);
    check_entry_clock(context, initial.state, 0x89bda339, 0x89bda510, 0x89bda52c, 3,
                      controls[0].rng.state, &games[0], &decisions[0].engine);
    codec_roundtrip(&games[1]);
    assert(controls[0].rng.state == controls[1].rng.state);
    Case2Clock *observed = &controls[1].clock;
    assert(observed->middle[0] == 49 && observed->middle[1] == 171);
    KiGame generated = before;
    Case2Clock derived;
    case2_init(&derived, initial.state, UINT64_C(0x89bda41a), UINT64_C(0x22a9));
    for (unsigned i = 0; i < MAX_DRAWS; ++i) {
        initial.draws[i] = (Draw){0xdeadbeef, 0xabadcafe, 0};
    }
    KiCpuAiNativeEngineContext call = context;
    call.boundary.game = &generated;
    call.boundary.random = NULL;
    call.boundary.random_checked = case2_derived;
    call.boundary.random_context = &derived;
    call.cycles = &derived.cycles;
    KiCpuAiNativeDecisionResult result = ki_cpu_ai_native_decide_game(&call);
    assert(derived.draws == 3 && !derived.rejected &&
           derived.cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
    exact_game(&generated, &games[0]);
    exact_decision(&result, &decisions[0]);
    codec_roundtrip(&generated);
    uint8_t a[KI_GAME_STATE_CAPACITY], b[KI_GAME_STATE_CAPACITY];
    size_t n = ki_game_save(&generated, a, sizeof a);
    assert(n && ki_game_save(&games[0], b, sizeof b) == n);
    assert(!memcmp(a, b, n));
    for (unsigned i = 0; i < 3; ++i) {
        assert(derived.counts[i] == controls[0].rng.draws[i].count &&
               derived.results[i] == controls[0].rng.draws[i].result &&
               derived.counts[i] != initial.draws[i].count);
    }
    assert(derived.state == controls[0].rng.state);
    for (unsigned window = 0; window < 2; ++window) {
        assert(derived.middle[window] == observed->middle[window] &&
               derived.blocks[window] == observed->blocks[window]);
        assert(!memcmp(derived.spans[window], observed->spans[window],
                       derived.blocks[window] * sizeof(KiCpuAiCyclesBlock)));
        for (unsigned i = 0; i < derived.blocks[window]; ++i) {
            KiCpuAiCyclesBlock block = derived.spans[window][i];
            printf("C2_BLOCK window=%u %08" PRIx32 " %08" PRIx32 " %08" PRIx32 " charge=%u\n",
                   window, block.first_pc, block.end_pc, block.next_pc, block.source_cycles);
        }
    }
    uint32_t old = derived.state, poison = 0xa5a5a5a5;
    assert(!case2_derived(&derived, &poison) && derived.state == old && poison == 0xa5a5a5a5 &&
           derived.draws == 3);
    case2_original_post(&before, &generated, post); /* Existing accepted POST owner projection. */
    puts("C2_NATIVE three_in_call_generated_Counts transcript_poisoned "
         "full_game_decision_codec_RNG_original_POST_equal initial_clock_conditioned");
}

typedef struct {
    Random rng;
    unsigned fail_after;
} Case2FailureControl;

static bool case2_failure_control(void *context, uint32_t *value) {
    Case2FailureControl *control = context;
    if (control->rng.index == control->fail_after) {
        return false;
    }
    *value = recorded_random(&control->rng);
    return true;
}

static void case2_rejections(const char *pre, const char *counts) {
    for (unsigned successful = 0; successful < 3; ++successful) {
        KiGame before;
        Random initial;
        KiCpuAiNativeEngineContext context = original_case(&before, &initial, pre, counts);
        KiGame generated = before, control_game = before;
        Case2Clock derived;
        case2_init(&derived, initial.state, UINT64_C(0x89bda41a),
                   successful ? UINT64_C(0x22a9) : UINT64_C(0x89bda41b));
        /* Deliberately unavailable observed cost at an actually reached block,
         * not a game-owner mutation or a fitted shorter interval. */
        derived.missing_on_pc = successful == 1 ? 0x8800f368u : successful == 2 ? 0x8800f5a0u : 0;
        context.boundary.game = &generated;
        context.boundary.random = NULL;
        context.boundary.random_checked = case2_derived;
        context.boundary.random_context = &derived;
        context.cycles = &derived.cycles;
        KiCpuAiNativeDecisionResult result = ki_cpu_ai_native_decide_game(&context);
        assert(derived.rejected && derived.draws == successful &&
               result.engine.event == KI_CPU_AI_ENGINE_UNSUPPORTED);
        assert(result.engine.source_address == (successful == 0   ? 0x8800f2e4u
                                                : successful == 1 ? 0x8800f598u
                                                                  : 0x880101ecu));
        Case2FailureControl oracle = {.rng = initial, .fail_after = successful};
        context.boundary.game = &control_game;
        context.boundary.random_checked = case2_failure_control;
        context.boundary.random_context = &oracle;
        context.cycles = NULL;
        KiCpuAiNativeDecisionResult expected = ki_cpu_ai_native_decide_game(&context);
        exact_game(&generated, &control_game);
        exact_decision(&result, &expected);
        assert(oracle.rng.index == successful && derived.state == oracle.rng.state);
        codec_roundtrip(&generated);
        if (successful) {
            assert(derived.cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE &&
                   derived.cycles.failure_pc == derived.missing_on_pc);
        }
    }
    KiCpuAiCycles cycles = {0};
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f56cu);
    ki_cpu_ai_cycles_divu(&cycles, 0x8800f56cu);
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE && !cycles.elapsed_cycles);
    cycles = (KiCpuAiCycles){.elapsed_cycles = UINT64_MAX - 34u};
    ki_cpu_ai_cycles_begin(&cycles, 0x8800f5a0u);
    ki_cpu_ai_cycles_divu(&cycles, 0x8800f5a0u);
    assert(cycles.status == KI_CPU_AI_CYCLES_INCOMPLETE &&
           cycles.elapsed_cycles == UINT64_MAX - 34u);
    puts("C2_FAILURE invalid_epoch unmodelled_second_third before_publication "
         "exact_partial_game_source_rng_codec wrong_DIVU_PC_overflow passed");
}

typedef struct {
    uint32_t addresses[32];
    unsigned reads, draws;
    KiCpuAiCycles *cycles;
} Case2Reads;

static bool case2_read(void *context, uint32_t address, uint8_t *value) {
    Case2Reads *r = context;
    assert(r->reads < 32);
    r->addresses[r->reads++] = address;
    return ki_cpu_ai_data_read_byte(NULL, address, value);
}

static uint32_t case2_order_random(void *context) {
    Case2Reads *r = context;
    ++r->draws;
    if (r->cycles) {
        ki_cpu_ai_cycles_finish(r->cycles, 0x88005bdcu);
    }
    return 0xc0b04bf9u;
}

static void case2_read_order(void) {
    for (unsigned variant = 0; variant < 5; ++variant) {
        KiCpuAiVmRecord records[2] = {{0}, {0}};
        KiCpuAiVmActor actors[2][2] = {{{0}}, {{0}}};
        KiCpuAiCycles cycles = {0};
        Case2Reads readers[2] = {{0}, {0}};
        uint8_t outputs[2][10] = {{0}};
        KiCpuAiInitialResult init[2];
        KiCpuAiTimedResult timed[2];
        for (unsigned enabled = 0; enabled < 2; ++enabled) {
            actors[enabled][1] = (KiCpuAiVmActor){.character = 8,
                                                  .facing = variant == 1 ? 2 : 0xfe,
                                                  .velocity_y = variant == 2 ? 1 : -1536,
                                                  .height = variant == 4 ? 1 : 0};
            KiCpuAiVmDirectContext vm = {.record = &records[enabled],
                                         .actors = actors[enabled],
                                         .self_slot = 1,
                                         .read_byte = case2_read,
                                         .read_context = &readers[enabled],
                                         .random = case2_order_random,
                                         .random_context = &readers[enabled]};
            KiCpuAiInitialContext initial = {
                .vm = &vm, .opponent_size = 5, .cycles = enabled ? &cycles : NULL};
            if (enabled) {
                ki_cpu_ai_cycles_begin(&cycles, 0x8800f394u);
                readers[enabled].cycles = &cycles;
            }
            init[enabled] = ki_cpu_ai_initial_step(&initial, 0x88082b5eu);
            assert(init[enabled].status == KI_CPU_AI_INITIAL_CONTINUE &&
                   init[enabled].next_pc == 0x88082b62u);
            init[enabled] = ki_cpu_ai_initial_step(&initial, init[enabled].next_pc);
            assert(init[enabled].status == KI_CPU_AI_INITIAL_TIMED_READY);
            KiCpuAiHint hint = {.delay = variant == 3 ? 25 : 0};
            uint8_t latch = 0;
            KiCpuAiTimedContext context = {.vm = &vm,
                                           .output = outputs[enabled],
                                           .opponent_size = 5,
                                           .effective_level = 13,
                                           .self_hint = &hint,
                                           .selection_latch = &latch,
                                           .cycles = enabled ? &cycles : NULL};
            timed[enabled] = ki_cpu_ai_vm_timed(&context);
        }
        const uint32_t expected[] = {0x88082b5e, 0x88082b5f, 0x88082b60, 0x88082b62,
                                     0x88082b63, 0x88082b65, 0x88082b64};
        assert(readers[0].reads == 7 && readers[1].reads == 7 && readers[0].draws == 1 &&
               readers[1].draws == 1);
        assert(!memcmp(readers[0].addresses, expected, sizeof expected) &&
               !memcmp(readers[1].addresses, expected, sizeof expected));
        assert(!memcmp(records, records + 1, sizeof records[0]) &&
               !memcmp(outputs, outputs + 1, sizeof outputs[0]));
        assert(timed[0].event == timed[1].event && cycles.status == KI_CPU_AI_CYCLES_COMPLETE);
        const unsigned expected_cycles[] = {119, 118, 106, 121, 109};
        assert(cycles.elapsed_cycles == expected_cycles[variant]);
        printf("C2_SOURCE_VARIANT kind=%u cycles=%" PRIu64 " source_only\n", variant,
               cycles.elapsed_cycles);
    }
    puts("C2_READ_ORDER actual_initial7_controls1_timedD5 compiled_bytes_identical "
         "NULL_observer_decisions_writes_exact");
}

int main(int argc, char **argv) {
    assert(argc == 4);
    case2_actual(argv[1], argv[2], argv[3]);
    case2_read_order();
    case2_rejections(argv[1], argv[3]);
    puts("C2_CYCLES first_middle49 second137ordinary_DIVU35_middle171 no_production_provider "
         "AI_inactive");
    return 0;
}
