/* Failure-capable engine requests; no Count provider or hint/combat ABI change.
 * Reuse the accepted canonical actor mapper and native diagnostics helpers. */
#define main cpu_ai_checked_existing_native_main
#include "cpu_ai_native_engine.c"
#undef main
#include "core/ai/cpu_ai_controls.h"

enum { CHECK_MEMORY = 128, CHECK_READS = 256 };

static const uint32_t CHECK_PC = UINT32_C(0x88082000);

typedef struct {
    unsigned attempts, successes, legacy_calls, fail_at;
    uint32_t state, value;
    bool recorded;
    Random original;
} CheckedRng;

static uint32_t checked_success(CheckedRng *rng) {
    uint32_t value = rng->recorded ? recorded_random(&rng->original) : rng->value;
    ++rng->successes;
    rng->state = value;
    return value;
}

static uint32_t checked_legacy(void *opaque) {
    CheckedRng *rng = opaque;
    ++rng->legacy_calls;
    ++rng->attempts;
    return checked_success(rng);
}

static bool checked_request(void *opaque, uint32_t *value) {
    CheckedRng *rng = opaque;
    ++rng->attempts;
    if (rng->fail_at && rng->attempts == rng->fail_at) {
        *value = UINT32_C(0xdeadbeef); /* Failed scratch must never be consumed. */
        return false;
    }
    *value = checked_success(rng);
    return true;
}

typedef struct {
    KiCpuAiState state;
    KiCpuAiVmActor actors[2];
    KiCpuAiVmDirectContext vm;
    KiCpuAiHint hint;
    uint8_t output[14], size, latch;
    uint32_t addresses[CHECK_MEMORY], reads[CHECK_READS];
    uint8_t values[CHECK_MEMORY];
    unsigned memory_count, read_count;
    CheckedRng rng;
} CheckedFixture;

typedef struct {
    uint32_t status, source, read, local;
} CheckedStop;

static void check_byte(CheckedFixture *f, uint32_t address, uint8_t value) {
    for (unsigned i = 0; i < f->memory_count; ++i) {
        if (f->addresses[i] == address) {
            f->values[i] = value;
            return;
        }
    }
    assert(f->memory_count < CHECK_MEMORY);
    f->addresses[f->memory_count] = address;
    f->values[f->memory_count++] = value;
}

static void check_word(CheckedFixture *f, uint32_t address, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i) {
        check_byte(f, address + i, (uint8_t)(value >> (i * 8u)));
    }
}

static bool check_read(void *opaque, uint32_t address, uint8_t *value) {
    CheckedFixture *f = opaque;
    assert(f->read_count < CHECK_READS);
    f->reads[f->read_count++] = address;
    for (unsigned i = 0; i < f->memory_count; ++i) {
        if (f->addresses[i] == address) {
            *value = f->values[i];
            return true;
        }
    }
    return false;
}

static void check_initialize(CheckedFixture *f, bool checked) {
    memset(f, 0, sizeof(*f));
    memset(f->state.records[0].bytes, 0xa5, 32);
    put_word(f->state.records[0].bytes, CHECK_PC);
    memset(f->output, 0xa5, sizeof(f->output));
    f->hint = (KiCpuAiHint){9, 1, 77};
    f->actors[0].character = 8;
    f->actors[0].action_mask = 63;
    f->actors[0].life = 0x7000;
    f->actors[0].cooldown = 77;
    f->actors[1].character = 2;
    f->actors[1].life = 0x7000;
    f->rng.state = UINT32_C(0x12345678);
    f->rng.fail_at = checked ? 1u : 0u;
    f->vm = (KiCpuAiVmDirectContext){.record = &f->state.records[0],
                                     .actors = f->actors,
                                     .globals = {.distance = 0xc000},
                                     .read_byte = check_read,
                                     .read_context = f,
                                     .random = checked ? checked_legacy : NULL,
                                     .random_context = &f->rng,
                                     .random_checked = checked ? checked_request : NULL};
}

static void selector_memory(CheckedFixture *f, unsigned category, unsigned count) {
    check_word(f, 0x88033dbcu, 0x88034000u);
    check_word(f, 0x88034000u + category * 4u, 0x88035000u);
    check_word(f, 0x88035000u, count);
    for (unsigned i = 0; i < count; ++i) {
        check_word(f, 0x88035004u + i * 4u, CHECK_PC + i * 2u);
    }
}

static KiCpuAiSelectorContext check_selector(CheckedFixture *f, unsigned category) {
    return (KiCpuAiSelectorContext){.record = f->vm.record,
                                    .shared = &f->state.selector,
                                    .category = category,
                                    .original_character = 8,
                                    .read_byte = check_read,
                                    .read_context = f,
                                    .random = f->vm.random,
                                    .random_context = &f->rng,
                                    .random_checked = f->vm.random_checked};
}

static KiCpuAiInitialContext check_initial(CheckedFixture *f) {
    return (KiCpuAiInitialContext){.vm = &f->vm,
                                   .shared = &f->state.selector,
                                   .selection_latch = &f->latch,
                                   .level = 13,
                                   .self_hint = &f->hint};
}

static KiCpuAiTimedContext check_timed(CheckedFixture *f) {
    return (KiCpuAiTimedContext){.vm = &f->vm,
                                 .output = f->output,
                                 .effective_level = 13,
                                 .selection_latch = &f->latch,
                                 .self_hint = &f->hint};
}

static void direct_memory(CheckedFixture *f, unsigned opcode) {
    f->vm.record->bytes[4] = (uint8_t)opcode;
    f->actors[0].hits = 3;
    f->actors[1].flags = 0x10;
    f->actors[1].second_bar = 1;
    f->actors[1].life = 0x1000;
    check_byte(f, CHECK_PC, (uint8_t)opcode);
    check_byte(f, CHECK_PC + 1, 0x53);
}

static CheckedStop source_case(CheckedFixture *f, unsigned site) {
    if (site < 2) {
        KiCpuAiInterruptGlobals globals = {.effective_level = 50, .opponent_size = &f->size};
        KiCpuAiInterruptContext ctx = {.state = &f->state,
                                       .output = f->output,
                                       .actors = f->actors,
                                       .self_hint = &f->hint,
                                       .globals = &f->vm.globals,
                                       .interrupt_globals = &globals,
                                       .read_byte = check_read,
                                       .read_context = f,
                                       .random = f->vm.random,
                                       .random_context = &f->rng,
                                       .random_checked = f->vm.random_checked};
        if (!site) {
            f->actors[0].flags = 0x10;
            f->actors[0].command_gate = 14;
        } else {
            ctx.views[0].finish = 1;
        }
        KiCpuAiInterruptResult r = ki_cpu_ai_interrupt_evaluate(&ctx);
        return (CheckedStop){r.event, r.source_address, r.read_address, r.local_pc};
    }
    if (site < 4) {
        f->vm.globals.distance = site == 2 ? 0x3000 : 0xc000;
        check_byte(f, 0x88033f02u, site == 2 ? 64 : 65);
        check_byte(f, CHECK_PC + 1, 1);
        KiCpuAiPolicyContext ctx = {.record = f->vm.record,
                                    .self = f->actors,
                                    .opponent = f->actors + 1,
                                    .globals = &f->vm.globals,
                                    .read_byte = check_read,
                                    .read_context = f,
                                    .random = f->vm.random,
                                    .random_context = &f->rng,
                                    .random_checked = f->vm.random_checked};
        KiCpuAiPolicyResult r = ki_cpu_ai_policy_category(&ctx, CHECK_PC);
        return (CheckedStop){r.status, r.source_address, r.read_address, 0};
    }
    if (site < 7) {
        unsigned category = site == 6 ? 1u : 5u;
        selector_memory(f, category, 1);
        if (site == 4) {
            f->state.selector.bytes[category * 32u + 1] = 0x10;
        }
        KiCpuAiSelectorContext ctx = check_selector(f, category);
        KiCpuAiSelectorResult r = ki_cpu_ai_select(&ctx);
        return (CheckedStop){r.status, r.source_address, r.read_address, 0};
    }
    if (site < 9 || site == 13 || site == 14) {
        unsigned opcode = site == 7 || site == 13 ? 26u : 1u;
        f->vm.record->bytes[4] = (uint8_t)opcode;
        check_byte(f, CHECK_PC, (uint8_t)opcode);
        check_byte(f, CHECK_PC + 1, 1);
        check_byte(f, CHECK_PC + 2, 17);
        check_byte(f, CHECK_PC + 3, 20);
        if (site >= 13) {
            KiCpuAiInitialContext ctx = check_initial(f);
            KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&ctx, CHECK_PC);
            return (CheckedStop){r.status, r.source_address, r.read_address, r.next_pc};
        }
        KiCpuAiControlsContext ctx = {.record = f->vm.record,
                                      .self = f->actors,
                                      .read_byte = check_read,
                                      .read_context = f,
                                      .random = f->vm.random,
                                      .random_context = &f->rng,
                                      .random_checked = f->vm.random_checked};
        KiCpuAiControlsResult r = ki_cpu_ai_controls_setup(&ctx);
        return (CheckedStop){r.status, r.source_address, r.read_address, 0};
    }
    if (site == 9) {
        direct_memory(f, 6);
        KiCpuAiVmResult r = ki_cpu_ai_vm_direct(&f->vm);
        return (CheckedStop){r.status, r.source_address, r.read_address, 0};
    }
    if (site == 12 || site == 17) {
        if (site == 12) {
            f->vm.record->bytes[4] = 1;
            f->vm.record->bytes[0x0d] = 7;
        } else {
            direct_memory(f, 12);
        }
        KiCpuAiTimedContext ctx = check_timed(f);
        KiCpuAiTimedResult r = ki_cpu_ai_vm_timed(&ctx);
        return (CheckedStop){r.event, r.source_address, r.read_address, r.local_pc};
    }
    unsigned opcode = site == 10 ? 18u : site == 11 ? 31u : site == 15 ? 13u : 6u;
    check_byte(f, CHECK_PC, (uint8_t)opcode);
    check_byte(f, CHECK_PC + 1, 127);
    if (site == 15) {
        check_byte(f, CHECK_PC + 1, 5);
        selector_memory(f, 5, 1);
    }
    if (site == 16) {
        direct_memory(f, 6);
    }
    KiCpuAiInitialContext ctx = check_initial(f);
    KiCpuAiInitialResult r = ki_cpu_ai_initial_step(&ctx, CHECK_PC);
    return (CheckedStop){r.status, r.source_address, r.read_address, r.next_pc};
}

static void exact_fixture(const CheckedFixture *a, const CheckedFixture *b) {
    assert(!memcmp(&a->state, &b->state, sizeof(a->state)) &&
           !memcmp(a->actors, b->actors, sizeof(a->actors)) &&
           !memcmp(&a->hint, &b->hint, sizeof(a->hint)) &&
           !memcmp(a->output, b->output, sizeof(a->output)) && a->size == b->size &&
           a->latch == b->latch && a->read_count == b->read_count &&
           !memcmp(a->reads, b->reads, a->read_count * sizeof(*a->reads)));
}

static void all_source_failures(void) {
    static const uint32_t addresses[] = {0x8800ee3c, 0x8800ef68, 0x8800f2ac, 0x8800f2e4, 0x8800f4ec,
                                         0x8800f564, 0x8800f598, 0x8800f884, 0x8800f8c0, 0x8800fa68,
                                         0x8800fbb0, 0x8800fbfc, 0x880101ec, 0x8800f884, 0x8800f8c0,
                                         0x8800f564, 0x8800fa68, 0x8800fa68};
    static const uint32_t statuses[] = {
        KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM, KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM,
        KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM,    KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM,
        KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM,  KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM,
        KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM,  KI_CPU_AI_CONTROLS_UNSUPPORTED_RANDOM,
        KI_CPU_AI_CONTROLS_UNSUPPORTED_RANDOM,  KI_CPU_AI_VM_UNSUPPORTED_RANDOM,
        KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM,   KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM,
        KI_CPU_AI_TIMED_UNSUPPORTED_RANDOM,     KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM,
        KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM,   KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM,
        KI_CPU_AI_INITIAL_UNSUPPORTED_RANDOM,   KI_CPU_AI_TIMED_UNSUPPORTED_RANDOM};
    for (unsigned site = 0; site < sizeof(addresses) / sizeof(*addresses); ++site) {
        CheckedFixture absent, checked;
        check_initialize(&absent, false);
        check_initialize(&checked, true);
        CheckedStop a = source_case(&absent, site), b = source_case(&checked, site);
        assert(a.status == statuses[site] && a.source == addresses[site] &&
               !memcmp(&a, &b, sizeof(a)));
        exact_fixture(&absent, &checked);
        assert(checked.rng.attempts == 1 && !checked.rng.successes && !checked.rng.legacy_calls &&
               checked.rng.state == UINT32_C(0x12345678));
        printf("CHECKED_SOURCE %08" PRIx32 " route=%u exact_null_stop prior_effects_reads\n",
               b.source, site);
    }
}

static void request_helper(void) {
    CheckedRng rng = {.fail_at = 1, .state = 7};
    uint32_t value = 99;
    assert(!ki_cpu_ai_random_request(checked_legacy, checked_request, &rng, &value));
    assert(value == 99 && rng.attempts == 1 && !rng.successes && !rng.legacy_calls &&
           rng.state == 7);
    rng = (CheckedRng){0};
    assert(ki_cpu_ai_random_request(NULL, checked_request, &rng, &value) && value == 0);
    assert(rng.attempts == 1 && rng.successes == 1 && !rng.legacy_calls);
    rng = (CheckedRng){.value = UINT32_MAX};
    assert(ki_cpu_ai_random_request(checked_legacy, NULL, &rng, &value) && value == UINT32_MAX);
    assert(rng.legacy_calls == 1 && rng.attempts == 1 && rng.successes == 1);
    value = 99;
    assert(!ki_cpu_ai_random_request(NULL, NULL, &rng, &value) && value == 99);
    puts("CHECKED_HELPER zero_fullword poisoned_false precedence no_legacy_fallback no_owner "
         "passed");
}

static void retry_failures(void) {
    for (unsigned used = 0; used < 2; ++used) {
        for (unsigned fallback = 0; fallback < 2; ++fallback) {
            CheckedFixture f;
            check_initialize(&f, true);
            selector_memory(&f, 5, 2);
            f.rng.fail_at = fallback ? 101u : 2u;
            f.rng.value = 1;
            f.state.selector.bytes[5u * 32u + 3u] = 0x10;
            if (used) {
                f.state.selector.bytes[5u * 32u + 1u] = 0x10;
                f.state.selector.bytes[5u * 32u + 2u] = (uint8_t)-10;
            }
            KiCpuAiSelectorState unchanged = f.state.selector;
            KiCpuAiSelectorContext ctx = check_selector(&f, 5);
            KiCpuAiSelectorResult r = ki_cpu_ai_select(&ctx);
            assert(r.status == KI_CPU_AI_SELECTOR_UNSUPPORTED_RANDOM &&
                   r.source_address == (fallback ? 0x8800f598u
                                        : used   ? 0x8800f4ecu
                                                 : 0x8800f564u));
            assert(f.rng.attempts == f.rng.fail_at && f.rng.successes == f.rng.fail_at - 1 &&
                   !f.rng.legacy_calls && f.rng.state == 1 &&
                   !memcmp(&unchanged, &f.state.selector, sizeof(unchanged)) &&
                   word(f.vm.record->bytes) == CHECK_PC);
        }
    }
    puts("CHECKED_RETRIES used_unused stop_second fallback101 retains100 "
         "no_script_feedback_or_retry passed");
}

static KiCpuAiNativeEngineContext canonical_case(KiGame *game, CheckedRng *rng,
                                                 const char *pre_path, const char *counts_path) {
    initialize(game);
    KiCpuAiNativeEngineContext ctx = bind(game, 1);
    FILE *pre = fopen(pre_path, "rb");
    assert(pre);
    ram_bytes(pre, 0x88089cc8u, &game->cpu_ai_state, sizeof(game->cpu_ai_state));
    ram_bytes(pre, 0x88087280u, game->cpu_ai_output, sizeof(game->cpu_ai_output));
    uint8_t actors[2][256];
    ram_bytes(pre, 0x8808bc00u, actors, sizeof(actors));
    for (unsigned p = 0; p < 2; ++p) {
        load_actor(game, p, actors[p]);
    }
    ctx.boundary.round_ticks = (uint8_t)ram_value(pre, 0x88086228u, 1);
    ctx.boundary.result_owner = (uint8_t)ram_value(pre, 0x88088522u, 1);
    ctx.danger_lock = (uint8_t)ram_value(pre, 0x88088521u, 1);
    ctx.result_ticks = (uint8_t)ram_value(pre, 0x88088523u, 1);
    ctx.world_axis_x = ram_value(pre, 0x88087b4cu, 4);
    ctx.world_axis_z = ram_value(pre, 0x88087b50u, 4);
    game->simulation.separation_distance_q8 = signed_word(ram_value(pre, 0x880861f4u, 4));
    KiCpuAiNativeSharedGlobals *shared = &game->cpu_ai_globals;
    shared->difficulty = (KiCpuAiDifficultyState){(uint8_t)ram_value(pre, 0x8808dc2cu, 1),
                                                  (uint8_t)ram_value(pre, 0x8808dc2eu, 1),
                                                  ram_value(pre, 0x88088578u, 4)};
    shared->global_danger = (uint8_t)ram_value(pre, 0x8808623cu, 1);
    shared->opponent_size = (uint8_t)ram_value(pre, 0x88088518u, 1);
    ram_bytes(pre, 0x88087b78u, shared->selection_latch, 4);
    *rng = (CheckedRng){.recorded = true, .state = ram_value(pre, 0x88087268u, 4)};
    rng->original.state = rng->state;
    assert(!fclose(pre));
    FILE *counts = fopen(counts_path, "r");
    assert(counts);
    char tag[40];
    assert(fscanf(counts, "%39s %x", tag, &rng->original.count) == 2 &&
           !strcmp(tag, "CPU_AI_ENGINE_COUNTS_V1"));
    assert(rng->original.count <= MAX_DRAWS);
    for (unsigned i = 0; i < rng->original.count; ++i) {
        Draw *d = &rng->original.draws[i];
        assert(fscanf(counts, "%" SCNx32 " %" SCNx32 " %" SCNx32, &d->count, &d->result,
                      &d->caller) == 3);
    }
    char extra[2];
    assert(fscanf(counts, "%1s", extra) == EOF && !ferror(counts) && !fclose(counts));
    ctx.boundary.random = checked_legacy;
    ctx.boundary.random_context = rng;
    return ctx;
}

static void codec_equal(const KiGame *a, const KiGame *b) {
    uint8_t first[KI_GAME_STATE_CAPACITY], second[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(a, first, sizeof(first));
    assert(size > 0);
    assert(ki_game_save(b, second, sizeof(second)) == size && !memcmp(first, second, size));
    KiGame restored;
    initialize(&restored);
    assert(ki_game_load(&restored, first, size));
    assert(ki_game_save(&restored, second, sizeof(second)) == size && !memcmp(first, second, size));
}

static void canonical_failures(const char *pre, const char *counts) {
    KiGame before;
    CheckedRng initial;
    KiCpuAiNativeEngineContext base = canonical_case(&before, &initial, pre, counts);
    KiGame null_game = before;
    KiCpuAiNativeEngineContext absent = base;
    absent.boundary.game = &null_game;
    absent.boundary.random = NULL;
    KiCpuAiNativeDecisionResult null_result = ki_cpu_ai_native_decide_game(&absent);
    assert(null_result.engine.stage == KI_CPU_AI_ENGINE_POLICY &&
           null_result.engine.stage_status == KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM &&
           null_result.engine.source_address == 0x8800f2e4u);
    uint8_t checkpoint[KI_GAME_STATE_CAPACITY];
    size_t size = ki_game_save(&before, checkpoint, sizeof(checkpoint));
    assert(size);
    for (unsigned failure = 1; failure <= 2; ++failure) {
        KiGame game = before;
        CheckedRng rng = initial;
        rng.fail_at = failure;
        KiCpuAiNativeEngineContext ctx = base;
        ctx.boundary.game = &game;
        ctx.boundary.random_context = &rng;
        ctx.boundary.random_checked = checked_request;
        KiCpuAiNativeDecisionResult r = ki_cpu_ai_native_decide_game(&ctx);
        assert(r.engine.event == KI_CPU_AI_ENGINE_UNSUPPORTED && !r.engine.read_address &&
               r.engine.stage ==
                   (failure == 1 ? KI_CPU_AI_ENGINE_POLICY : KI_CPU_AI_ENGINE_ACCEPT) &&
               r.engine.stage_status == KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM &&
               r.engine.source_address == (failure == 1 ? 0x8800f2e4u : 0x8800f564u));
        assert(rng.attempts == failure && rng.successes == failure - 1 && !rng.legacy_calls &&
               rng.original.index == failure - 1 && rng.original.state == rng.state &&
               rng.state == (failure == 1 ? initial.state : UINT32_C(0x1d2e2215)));
        KiGame expected = null_game;
        if (failure == 1) {
            exact_decision(&r, &null_result);
        } else {
            expected.cpu_ai_state.records[1].bytes[0x18] = 19;
            expected.cpu_ai_state.records[1].bytes[0x19] = 0;
            expected.cpu_ai_state.records[1].bytes[0x1a] = 19;
        }
        exact_game(&game, &expected);
        codec_equal(&game, &expected);
        /* Restore pre-call owners/provider separately, with an unrelated call between.
         * Do not re-enter the failed call as though it had no partial effects. */
        KiGame unrelated;
        initialize(&unrelated);
        KiCpuAiNativeEngineContext other = bind(&unrelated, 0);
        (void)ki_cpu_ai_native_decide_game(&other);
        KiGame replay;
        initialize(&replay);
        assert(ki_game_load(&replay, checkpoint, size));
        CheckedRng rr = initial;
        rr.fail_at = failure;
        ctx.boundary.game = &replay;
        ctx.boundary.random_context = &rr;
        KiCpuAiNativeDecisionResult again = ki_cpu_ai_native_decide_game(&ctx);
        exact_decision(&r, &again);
        exact_game(&game, &replay);
        codec_equal(&game, &replay);
        assert(rr.attempts == rng.attempts && rr.successes == rng.successes &&
               rr.state == rng.state);
    }
    puts("CHECKED_CANONICAL first_second_fail exact_partial_game_codec_D8_history_category "
         "RNG_restore_interleave passed");
}

static void canonical_success(const char *pre, const char *counts, bool checked_only) {
    KiGame first;
    CheckedRng legacy;
    KiCpuAiNativeEngineContext a = canonical_case(&first, &legacy, pre, counts);
    KiGame second = first;
    CheckedRng checked = legacy;
    KiCpuAiNativeEngineContext b = a;
    b.boundary.game = &second;
    b.boundary.random_context = &checked;
    b.boundary.random_checked = checked_request;
    if (checked_only) {
        b.boundary.random = NULL;
    }
    KiCpuAiNativeDecisionResult ra = ki_cpu_ai_native_decide_game(&a),
                                rb = ki_cpu_ai_native_decide_game(&b);
    exact_decision(&ra, &rb);
    exact_game(&first, &second);
    codec_equal(&first, &second);
    assert(legacy.successes == legacy.original.count && checked.successes == legacy.successes &&
           checked.attempts == legacy.attempts && !checked.legacy_calls &&
           legacy.legacy_calls == legacy.successes && checked.state == legacy.state &&
           checked.original.state == legacy.original.state);
    puts("CHECKED_SUCCESS original_complete_call legacy_checked game_decision_codec_RNG_exact");
}

static void begin_forwarding(void) {
    KiGame a, b;
    initialize(&a);
    b = a;
    a.combat.players[1].flags = b.combat.players[1].flags = 0x10;
    a.combat.players[1].command_gate = b.combat.players[1].command_gate = 14;
    CheckedRng rng = {.fail_at = 1, .state = 123};
    KiCpuAiNativeGameContext first = {.game = &a, .self_slot = 1};
    KiCpuAiNativeGameContext second = {.game = &b,
                                       .self_slot = 1,
                                       .random = checked_legacy,
                                       .random_context = &rng,
                                       .random_checked = checked_request};
    KiCpuAiNativeResult r = ki_cpu_ai_native_begin_game(&first),
                        s = ki_cpu_ai_native_begin_game(&second);
    assert(r.interruption_ran && s.interruption_ran &&
           r.interruption.event == KI_CPU_AI_INTERRUPT_UNSUPPORTED_RANDOM &&
           s.interruption.event == r.interruption.event &&
           s.interruption.source_address == 0x8800ee3cu);
    exact_game(&a, &b);
    codec_equal(&a, &b);
    assert(rng.attempts == 1 && !rng.successes && !rng.legacy_calls && rng.state == 123);
}

int main(int argc, char **argv) {
    assert(argc == 4 || argc == 6);
    request_helper();
    all_source_failures();
    retry_failures();
    begin_forwarding();
    canonical_failures(argv[1], argv[3]);
    canonical_success(argv[1], argv[3], false);
    original(argv[1], argv[2], argv[3], NULL);
    if (argc == 6) {
        canonical_success(argv[4], argv[5], true);
    }
    printf("CHECKED_RNG engine13 nested5 canonical_fixtures=%u no_fake_word no_Count_provider "
           "hints_unchanged AI_inactive\n",
           argc == 6 ? 2u : 1u);
    return 0;
}
