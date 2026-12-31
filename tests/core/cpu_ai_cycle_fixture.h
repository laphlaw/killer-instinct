/* Shared retained original complete-call setup. Requires the accepted native
 * engine fixture helpers; this adds no production RAM reader or mapper. */
static void cycle_fixture_counts(Random *r, const char *path) {
    FILE *file = fopen(path, "r");
    assert(file);
    char tag[40];
    assert(fscanf(file, "%39s %x", tag, &r->count) == 2 && !strcmp(tag, "CPU_AI_ENGINE_COUNTS_V1"));
    assert((r->count == 2 || r->count == 3) && r->count <= MAX_DRAWS);
    for (unsigned i = 0; i < r->count; ++i) {
        assert(fscanf(file, "%" SCNx32 " %" SCNx32 " %" SCNx32, &r->draws[i].count,
                      &r->draws[i].result, &r->draws[i].caller) == 3);
    }
    assert(r->draws[0].caller == 0x8800f2ecu);
    assert(r->draws[1].caller == (r->count == 2 ? 0x8800f56cu : 0x8800f5a0u));
    if (r->count == 3) {
        assert(r->draws[2].caller == 0x880101f4u);
    }
    char extra[2];
    assert(fscanf(file, "%1s", extra) == EOF && !ferror(file) && !fclose(file));
}

static KiCpuAiNativeEngineContext load_call_owners(KiGame *game, Random *rng, FILE *pre) {
    initialize(game);
    KiCpuAiNativeEngineContext ctx = bind(game, 1);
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
    *rng = (Random){.state = ram_value(pre, 0x88087268u, 4)};
    return ctx;
}

static inline KiCpuAiNativeEngineContext
original_case(KiGame *game, Random *rng, const char *pre_path, const char *counts_path) {
    FILE *pre = fopen(pre_path, "rb");
    assert(pre);
    KiCpuAiNativeEngineContext ctx = load_call_owners(game, rng, pre);
    cycle_fixture_counts(rng, counts_path);
    assert(!fclose(pre));
    return ctx;
}

/* Independent debugger observations at EBAC, the last MFC0 and the caller. The native
 * call gets only the entry timestamp, Count epoch and original RNG word. */
static inline void check_entry_clock(KiCpuAiNativeEngineContext ctx, uint32_t seed, uint64_t entry,
                                     uint64_t last, uint64_t returned, unsigned draws,
                                     uint32_t final_rng, const KiGame *expected,
                                     const KiCpuAiEngineResult *diagnostics) {
    const KiGame *before = ctx.boundary.game;
    KiGame copy = *before;
    ctx.boundary.game = &copy;
    ctx.boundary.random = NULL;
    ctx.boundary.random_context = NULL;
    KiCpuAiClock clock = {.entry_cycles = entry, .count_epoch = 0x22a9, .rng_state = seed};
    KiCpuAiEngineResult result = ki_cpu_ai_native_engine_clocked(&ctx, &clock);
    assert(!clock.failure_pc && clock.draws == draws && clock.last_sample_cycles == last);
    assert(clock.rng_state == final_rng && clock.return_cycles == returned);
    exact_game(&copy, expected);
    exact_diagnostics(&result, diagnostics);
    for (unsigned i = 0; i < 2; ++i) {
        copy = *before;
        clock.entry_cycles = i ? UINT64_MAX - 7 : clock.count_epoch - 1;
        clock.rng_state = seed;
        result = ki_cpu_ai_native_engine_clocked(&ctx, &clock);
        assert(result.event == KI_CPU_AI_ENGINE_UNSUPPORTED &&
               result.stage_status == KI_CPU_AI_POLICY_UNSUPPORTED_RANDOM);
        assert(clock.failure_pc == 0x88005bf0 && !clock.draws && !clock.return_cycles &&
               !clock.last_sample_cycles && clock.rng_state == seed);
    }
}
