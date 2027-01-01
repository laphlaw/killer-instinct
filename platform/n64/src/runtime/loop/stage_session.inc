/* Opening an arena and starting a fight in it. */

static void reset_arena_fight(KiN64ArenaRenderer *stage, unsigned cpu_mask) {
    ki_n64_arena_reset(stage, &game, characters[0], characters[1], cpu_mask);
    game.combat.easy_combo_breakers = ki_n64_easy_combo_breakers();
    game.combat.bug_fixes = ki_n64_bug_fixes();
}

static void begin_original_cpu(bool attract, unsigned progression) {
    if (!attract && frontend.active && frontend.session.mode == KI_SESSION_ARCADE) {
        game.combat.easy_combo_breakers |= frontend.session.breaker_ports == 3;
    }
    game.combat.cpu_breaker_frequency =
        attract ? KI_CPU_BREAKERS_ARCADE : ki_n64_cpu_breaker_frequency();
    ki_n64_arcade_cpu_begin(
        &original_cpu, &cpu_difficulty, &game, characters, arena, attract, progression,
        ki_n64_cpu_difficulty(), frontend.active ? frontend.session.rng : 0,
        frontend.active && frontend.session.mode == KI_SESSION_ARCADE ? frontend.session.speed_ports
                                                                      : 0);
}

/* Two framebuffers are enough while a stage loads; the pause snapshot's
 * third one then holds the badge's recorded turn. Each frame afterwards
 * chooses its own number of buffers again. A load from the pause menu (a
 * combo trial or a new practice stage) leaves the paused fight, so its
 * snapshot is no longer needed; the badge leaves the last picture there. */
static void *load_badge_spare_frame(void) {
    flat_display_select(false);
    return display_get_num_buffers() == 2 ? pause_backdrop : NULL;
}

/* Keep the largest allocation reserved across phase transitions. Small DCS
 * command allocations must not split the only region that can hold an arena. */
static void load_stage_bank(KiN64ArenaRenderer *stage, unsigned next_arena,
                            const KiStagePreload *preload) {
    ki_n64_boxing_gym_audio_leave();
    uint64_t io_started = get_ticks();
    /* Chicago Rooftop feeds rendered pixels into future canonical visual state. Keep its
     * feedback full until a separately qualified visible-only option exists. */
    if (next_arena == KI1_STAGE_CHICAGO_ROOFTOP && !ki_n64_effects_extras()) {
        ki_n64_effects_set_extras(1);
        debugf("FX_OPTIONS extras=1 stage=7 feedback_full=1\n");
    }
    ki_n64_layered_object_source_bind(NULL, NULL, 0);
    const KiArenaSpec *spec = ki_n64_arena_spec(next_arena);
    assertf(spec, "Unsupported arena ID: %u", next_arena);
    const char *path = spec->path;
    KI_BOOT_TRACE("08B: Before arena file open", next_arena);
    int n = 0;
    pump_game_audio();
    ki_crash_stage_open(path, next_arena, frontend.bank_bytes, ki_n64_audio_load_active());
    ki_n64_fighter_movie_workspace(true);
    /* Leave the VS portraits on screen for Arcade and two-player matches.
     * Practice and combo trials run outside the frontend session. */
    if (!frontend.active || ki_session_attract(&frontend.session)) {
        ki_n64_load_badge_begin(pause_backdrop_active ? pause_backdrop : NULL,
                                load_badge_spare_frame);
    }
    if (!ki_n64_asset_load_stage(path, frontend.bank, frontend.bank_bytes, &n, preload)) {
        ki_n64_fatal("Cart64 arena decode failed: %s", path);
    }
    ki_n64_load_badge_unpacked();
    ki_n64_fighter_movie_workspace(false);
    assertf(n > 0 && (unsigned)n <= frontend.bank_bytes, "Cart64 arena length invalid");
    pump_game_audio();
    stage->bank_capacity = frontend.bank_bytes;
    KI_BOOT_TRACE("08G: Before arena bind", n);
    ki_n64_arena_open(stage, next_arena, frontend.bank, n, &stage_workspace);
    /* Reapply desired choice after stage ownership/overlay reset. Other banks stay exact. */
    ki_stage_nearest_enable(bg_sample_fast);
    sampling_report.active = sampling_report.arena = ~0u;
    debugf("BG_SAMPLE_STAGE desired=%u arena=%u available=%u\n", bg_sample_fast, next_arena,
           bg_sample_available(stage));
    if (next_arena == KI1_STAGE_CANYON || next_arena == KI1_STAGE_COLISEUM) {
        size_t offset = ki_n64_layered_object_cache_offset(n);
        assertf(offset + KI_N64_LAYERED_OBJECT_CACHE_BYTES <= frontend.bank_bytes,
                "Layered object cache lease capacity");
        ki_n64_layered_object_source_bind((uint8_t *)frontend.bank + 336,
                                          (uint8_t *)frontend.bank + offset,
                                          KI_N64_LAYERED_OBJECT_CACHE_BYTES);
    }
    ki_n64_load_badge_end();
    ki_crash_stage_ready(n);
    ki_io_pause_ticks += get_ticks() - io_started;
}

static void load_reserved_stage(KiN64ArenaRenderer *stage, unsigned next_arena) {
    load_stage_bank(stage, next_arena, NULL);
}

static void open_match_stage(GameLoop *loop, const KiStagePreload *preload) {
    load_stage_bank(&loop->stage, arena, preload);
    ki_n64_arena_serial_profile(&loop->stage, loop->debug.profile);
    loop->stage_loaded = true;
}

static void open_stage(GameLoop *loop) {
    open_match_stage(loop, NULL);
}

static void close_stage(GameLoop *loop) {
    if (loop->stage_loaded) {
        ki_n64_arena_close(&loop->stage);
        loop->stage_loaded = false;
    }
}

static unsigned reset_session_fighters(KiN64ArenaRenderer *stage) {
    unsigned side = ki_session_fight_side(&frontend.session, 0);
    characters[0] = frontend.session.characters[side];
    characters[1] = frontend.session.characters[side ^ 1];
    bool attract = ki_session_attract(&frontend.session);
    unsigned mask = frontend.session.phase == KI_SESSION_ATTRACT_DEMO
                        ? 3
                        : ki_session_cpu_mask(&frontend.session);
    if (cpu_p2 && frontend.session.mode == KI_SESSION_VERSUS && !attract) {
        mask |= 2;
    }
    reset_arena_fight(stage, mask);
    simulation->stage = arena;
    original_cpu.initialized = false;
    for (unsigned p = 0; p < 2; ++p) {
        game.combat.vitals[p].score = frontend.session.score[p ^ side];
        game.hud.players[p].score = frontend.session.score[p ^ side];
    }
    ki_n64_frontend_apply_palettes(&frontend, &game);
    begin_original_cpu(attract, frontend.session.bout);
    ki_n64_chicago_rooftop_inputs_changed(stage);
    return mask;
}
