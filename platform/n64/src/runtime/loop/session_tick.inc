/* One tick of the session: menus, movies and the bouts they lead to. */

/* The session before its tick, to see what the tick changed. */
typedef struct {
    KiSessionPhase phase;
    unsigned ticks;
    bool credits, extras_open, extras_playing;
} SessionBefore;

static void read_session_input(LoopInput *input, const GameFrame *frame, const KiTickInput *record,
                               unsigned held[2], unsigned pressed[2]) {
    const bool ui = ki_n64_frontend_ui(&frontend);
    for (unsigned p = 0; p < 2; ++p) {
        held[p] = record->held[p];
        pressed[p] = record->pressed[p] | input->menu_edges[p];
        if (ui) {
            held[p] = (held[p] & 15u) | (!frame->held[p].z && !input->resume_blocked[p]
                                             ? attack_buttons(frame->held[p]) << 4
                                             : 0);
            pressed[p] = (record->pressed[p] & 15u) | input->menu_edges[p];
        }
    }
    input->menu_edges[0] = input->menu_edges[1] = 0;
}

/* Returns the KI_N64_LOCAL_ event, if a player joined, left or changed sides. */
static unsigned update_local_players(LoopInput *input, const GameFrame *frame, unsigned held[2],
                                     unsigned pressed[2]) {
    if (ki_n64_frontend_title_submenu(&frontend)) {
        input->menu_starts = 0;
    }
    for (unsigned p = 0; p < 2; ++p) {
        if ((frame->connected_mask & (1u << p)) &&
            ki_n64_frontend_title_arcade_press(&frontend, pressed[p])) {
            input->menu_starts |= 1u << p;
        }
    }
    unsigned event =
        ki_n64_local_players_input(&local_players, &frontend.session, frame->connected_mask,
                                   input->menu_starts, held, pressed, &input->menu_confirm);
    input->menu_starts = 0;
    if (event) {
        if (event == KI_N64_LOCAL_JOIN || event == KI_N64_LOCAL_VERSUS) {
            cpu_p2 = false;
        }
        debugf("LOCAL_PLAY event=%u connected=%u mode=%u human_port=%u phase=%u\n", event,
               frame->connected_mask, frontend.session.mode, local_players.human_port,
               frontend.session.phase);
        if (event == KI_N64_LOCAL_JOIN) {
            ki_n64_boxing_gym_audio_leave();
            /* 2352c: the arcade plays its Start sound for a challenger, then 22e6c's music. */
            KiSoundEvent cue = {
                .tick = frontend.session.ticks, .source = 0x8802352c, .value = 1417, .direct = 1};
            optional_audio_event(NULL, &cue);
            cue.source = 0x88022e6c;
            cue.value = 9;
            optional_audio_event(NULL, &cue);
        }
    }
    return event;
}

static void begin_timeout_result(void) {
    unsigned winner = ki_session_fight_side(&frontend.session, frontend.session.winner);
    bool started = ki_combat_begin_timeout(&game.combat, &game.simulation, winner,
                                           audio_enabled ? ki_n64_audio_event : NULL, NULL);
    if (!started) {
        ki_n64_fatal("Timeout result cinematic could not start");
    }
}

/* The arcade adjusts its difficulty after every bout against the CPU. */
static void adjust_cpu_difficulty(void) {
    original_cpu.previous_result = ki_session_result_a1(&frontend.session, &game.combat);
    KiCpuAiDifficultyResult adjusted = ki_cpu_ai_difficulty_adjust_slots(
        &game.cpu_ai_globals.difficulty, (uint8_t)frontend.session.bout, game.combat.cpu_mask,
        original_cpu.previous_result);
    assertf(adjusted.status == KI_CPU_AI_DIFFICULTY_RESET_REQUIRED,
            "Original CPU result adjustment failed");
    cpu_difficulty = game.cpu_ai_globals.difficulty;
}

static void follow_session_phase(GameLoop *loop, GameFrame *frame, KiSessionPhase old_phase) {
    const KiSessionPhase phase = frontend.session.phase;
    if (old_phase == KI_SESSION_VERSUS_CONTINUE && phase == KI_SESSION_LADDER) {
        local_players.human_port = frontend.session.input_player;
    }
    frame->skipped_ladder = old_phase == KI_SESSION_LADDER && phase == KI_SESSION_MATCH_LOAD;
    if (perf_capture) {
        perf_transition(old_phase, &frontend.session);
    }
    loop->input.menu_confirm = loop->input.menu_back = false;
    if (audio_enabled && frontend.practice_selecting && old_phase == KI_SESSION_SELECT &&
        phase == KI_SESSION_CONFIRM) {
        ki_n64_audio_mark_practice_name(ki_selection_name_cue(frontend.session.characters[1], 1),
                                        frontend.session.ticks);
    }
    if (frontend.session.timed_out) {
        begin_timeout_result();
    }
    if (old_phase == KI_SESSION_FIGHT && phase == KI_SESSION_RESULT &&
        frontend.session.mode == KI_SESSION_ARCADE) {
        adjust_cpu_difficulty();
    }
}

static void report_match(unsigned cpu_mask) {
    uint32_t bank_hash = 2166136261u;
    for (unsigned i = 0; i < sizeof frontend.source_palettes; ++i) {
        bank_hash = (bank_hash ^ frontend.source_palettes[i]) * 16777619u;
    }
    debugf("UI_MATCH character1=%u character2=%u palette1=%u palette2=%u stage=%u "
           "cpu_mask=%u source_palette_fnv=%lu easy_combo_breakers=%u\n",
           characters[0], characters[1], (unsigned)game.combat.commands[0].body_palette,
           (unsigned)game.combat.commands[1].body_palette, arena, cpu_mask,
           (unsigned long)bank_hash, game.combat.easy_combo_breakers);
}

/* Release the menus and open the arena of the next bout. */
static const KiStagePreload *load_match_arena(GameLoop *loop, KiSessionPhase old_phase) {
    ki_n64_boxing_gym_audio_leave();
    /* Capture before releasing UI; fighter projectile/morph colors
     * borrow the stable67-palette bank for the full fight. */
    if (frontend.ui) {
        ki_n64_frontend_capture_palettes(&frontend);
    }
    const KiSession *session = &frontend.session;
    const bool attract = ki_session_attract(session);
    unsigned target = attract || session->mode == KI_SESSION_ARCADE ? session->arena : manual_arena;
    if (!attract && session->mode == KI_SESSION_VERSUS) {
        /* Two players get a random stage for every bout. */
        const uint64_t seed = get_ticks();
        target = ki_n64_practice_random_stage((uint32_t)(seed ^ (seed >> 32)));
        debugf("VERSUS_RANDOM_STAGE stage=%u from_phase=%u\n", target, old_phase);
    }
    if (!attract && session->mode == KI_SESSION_ARCADE && !session->fixed_arena &&
        ki_n64_ladder_alternate_stages() && (session->rng & 1u)) {
        target = ki_n64_ladder_alternate(target);
    }
    const KiStagePreload *preload = NULL;
    if (frontend.stage_preload && session->mode == KI_SESSION_ARCADE &&
        old_phase == KI_SESSION_MATCH_LOAD && frontend.preload_arena == target) {
        unsigned bytes = ki_n64_stage_preload_stop(frontend.stage_preload);
        debugf("STAGE_PRELOAD arena=%u bytes=%u\n", target, bytes);
        preload = frontend.stage_preload;
        frontend.stage_preload = NULL;
    }
    unsigned side = ki_session_fight_side(session, 0);
    ki_crash_match_begin((KiCrashMatch){
        .arena = target,
        .from_phase = old_phase,
        .to_phase = frontend.session.phase,
        .mode = frontend.session.mode,
        .bout = frontend.session.bout,
        .tick = frontend.session.ticks,
        .p1 = session->characters[side],
        .p2 = session->characters[side ^ 1],
    });
    ki_n64_frontend_sync(&frontend);
    /* The transition may register the converter after the old arena closed. */
    ki_n64_frame_color_release();
    ki_crash_history(KI_CRASH_AFTER_UI_RELEASE, 0, 0);
    assertf(ki_n64_arena_spec(target), "Arcade arena %u is not implemented yet", target);
    if (arena != target) {
        close_stage(loop);
    }
    arena = target;
    return preload;
}

static void start_session_match(GameLoop *loop, GameFrame *frame, KiTickInput *record,
                                KiSessionPhase old_phase) {
    const KiStagePreload *preload = load_match_arena(loop, old_phase);
    bool movie_handoff = old_phase == KI_SESSION_MATCH_LOAD;
    bool handoff_audio = movie_handoff && frontend.ui_audio_allowed;
    if (handoff_audio) {
        ki_crash_history(KI_CRASH_BEFORE_AUDIO_LOAD, 0, 0);
        ki_n64_audio_handoff_load_begin();
        ki_crash_audio_load = true;
        ki_crash_history(KI_CRASH_AFTER_AUDIO_LOAD, 0, 0);
        frame->handoff_present_pending = true;
    }
    if (!loop->stage_loaded) {
        open_match_stage(loop, preload);
    }
    if (frame->handoff_present_pending) {
        ki_n64_audio_load_service();
    }
    unsigned mask = reset_session_fighters(&loop->stage);
    record->tick = simulation->tick;
    loop->last_audio_tick = (unsigned)simulation->tick;
    if (frame->debug_eyedol) {
        unsigned cpu = ki_session_fight_side(&frontend.session, 1);
        const KiVitalState *vital = &game.combat.vitals[cpu];
        debugf("DEBUG_EYEDOL human=%u opponent=%u bout=%u stage=%u life=%u "
               "final_bar=%u records=%u\n",
               characters[cpu ^ 1], characters[cpu], frontend.session.bout, arena, vital->life_q8,
               vital->second_bar, frontend.session.records != NULL);
    }
    if (movie_handoff) {
        /* Arena loading advances audio time only. */
        restart_clock_at_tick(&loop->clock);
    }
    if (!handoff_audio && audio_enabled) {
        ki_n64_audio_stage_music(ki_n64_arena_spec(arena)->music, frontend.session.ticks);
    }
    report_match(mask);
}

/* The arena bank becomes UI storage on a loss, a draw or a challenge.
 * Service audio during the load and give the UI a fresh clock. */
static bool load_session_screen(KiSessionPhase old_phase, unsigned local_event) {
    const bool challenge_load = local_event == KI_N64_LOCAL_JOIN &&
                                frontend.session.phase == KI_SESSION_SELECT &&
                                (!frontend.ui || frontend.selection_flash_borrowed);
    /* Arcade primes portraits on the ladder. Local versus opens and primes
     * them here, before the movie clock and its cue begin. */
    const bool versus_load = frontend.session.mode == KI_SESSION_VERSUS &&
                             frontend.session.phase == KI_SESSION_VERSUS_MOVIE &&
                             old_phase != KI_SESSION_VERSUS_MOVIE;
    const bool loss_load =
        !frontend.ui && ki_n64_frontend_loss_screen(&frontend.session, frontend.session.phase);
    const bool draw_load =
        old_phase == KI_SESSION_RESULT && frontend.session.phase == KI_SESSION_SELECT;
    const bool selection_after_loss = frontend.session.phase == KI_SESSION_SELECT &&
                                      ki_n64_frontend_loss_screen(&frontend.session, old_phase);
    const bool scores_load = frontend.title_scores_open && !frontend.records_art_loaded;
    const bool screen_load = challenge_load || versus_load || loss_load || draw_load || scores_load;
    const bool load_audio = screen_load && frontend.ui_audio_allowed && !ki_n64_audio_load_active();
    if (load_audio) {
        ki_n64_audio_load_begin();
    }
    ki_n64_frontend_sync(&frontend);
    if (load_audio) {
        ki_n64_audio_load_end();
    }
    return screen_load || selection_after_loss;
}

static bool extras_changed(const SessionBefore *before) {
    return before->extras_open != frontend.extras_open ||
           before->extras_playing != frontend.extras_playing;
}

static bool between_bouts(KiSessionPhase old_phase) {
    const KiSessionPhase phase = frontend.session.phase;
    return old_phase != phase &&
           (phase == KI_SESSION_INITIALS || phase == KI_SESSION_VERSUS_CONTINUE ||
            (old_phase == KI_SESSION_VERSUS_CONTINUE && phase == KI_SESSION_SELECT) ||
            ((old_phase == KI_SESSION_RESULT || old_phase == KI_SESSION_VICTORY_MOVIE ||
              old_phase == KI_SESSION_INITIALS || old_phase == KI_SESSION_VERSUS_CONTINUE) &&
             phase == KI_SESSION_LADDER));
}

/* Whether the tick moved to other media, which starts a fresh presentation interval. */
static bool session_media_changed(const SessionBefore *before) {
    const KiSessionPhase phase = frontend.session.phase;
    const bool resume_attract =
        before->phase != KI_SESSION_ATTRACT_MOVIE && phase == KI_SESSION_ATTRACT_MOVIE;
    const bool wake_from_demo =
        before->phase == KI_SESSION_ATTRACT_DEMO && phase == KI_SESSION_TITLE;
    unsigned credits_tick;
    const bool credits = ki_n64_frontend_credits_tick(&frontend, &credits_tick);
    const bool start_ending = before->phase != phase &&
                              (phase == KI_SESSION_BOSS_MOVIE || phase == KI_SESSION_ENDING_MOVIE);
    return resume_attract || wake_from_demo || start_ending || before->credits != credits ||
           extras_changed(before) || between_bouts(before->phase);
}

static void track_ending_clock(LoopUi *ui) {
    if (ui->ending_clock.start) {
        debugf("ENDING_CLOCK ticks=%u elapsed_us=%u gap_delta=%u queued_us=%u\n",
               frontend.session.ticks - ui->ending_clock.tick,
               TIMER_MICROS(get_ticks() - ui->ending_clock.start),
               ki_n64_audio_gap_count() - ui->ending_clock.gaps,
               audio_enabled ? ki_n64_audio_pending_us() : 0);
        ui->ending_clock.start = 0;
    }
    unsigned local;
    if (ki_n64_frontend_ending_scene(&frontend, &local)) {
        ui->ending_clock.start = get_ticks();
        ui->ending_clock.tick = frontend.session.ticks;
        ui->ending_clock.gaps = ki_n64_audio_gap_count();
    }
}

/* Start a fresh presentation interval at the media boundary.
 * Preserve the next authored tick and all PCM already queued. */
static void start_media_epoch(LoopClock *clock) {
    debugf("CART_MOVIE_EPOCH phase=%u tick=%u debt_ticks=%u\n", frontend.session.phase,
           frontend.session.ticks, (unsigned)(clock_due(clock) / clock->tick_denominator));
    restart_clock_at_tick(clock);
}

/* Returns whether the fight advances, and replaces the record's input with the session's. */
static bool step_session(GameLoop *loop, GameFrame *frame, KiTickInput *record) {
    LoopInput *input = &loop->input;
    unsigned held[2], pressed[2], output[2], credits_tick;
    read_session_input(input, frame, record, held, pressed);
    const SessionBefore before = {
        .phase = frontend.session.phase,
        .ticks = frontend.session.phase_ticks,
        .credits = ki_n64_frontend_credits_tick(&frontend, &credits_tick),
        .extras_open = frontend.extras_open,
        .extras_playing = frontend.extras_playing,
    };
    const unsigned local_event = update_local_players(input, frame, held, pressed);
    frontend.session.portrait_starts = 0;
    if (before.phase == KI_SESSION_VERSUS_MOVIE && frontend.session.mode == KI_SESSION_ARCADE) {
        for (unsigned port = 0; port < 2; ++port) {
            if ((frame->connected_mask & (1u << port)) && frame->held[port].start) {
                frontend.session.portrait_starts |= 1u << (port ^ local_players.human_port);
            }
        }
    }
    const bool advance = ki_n64_frontend_step(&frontend, &game, held, pressed, input->menu_confirm,
                                              input->menu_back, output);
    follow_session_phase(loop, frame, before.phase);
    /* The initials cue is already queued. Keep mixing it with the outgoing
     * fight audio while the backdrop is captured and the records UI loads. */
    const bool initials_load = before.phase != KI_SESSION_INITIALS &&
                               frontend.session.phase == KI_SESSION_INITIALS &&
                               frontend.ui_audio_allowed && !ki_n64_audio_load_active();
    if (initials_load) {
        ki_n64_audio_load_begin();
        ki_n64_audio_load_service();
    }
    sync_records_backdrop(&loop->stage, before.phase, before.ticks);
    if (initials_load) {
        ki_n64_audio_load_service();
    }
    const bool ui = ki_n64_frontend_ui(&frontend);
    if (ui) {
        close_stage(loop);
    }
    /* Attract wake requests a reset while selection still owns the bank.
     * No gameplay advances there; the next bout resets after UI release. */
    if (frontend.session.reset_match && !ui) {
        start_session_match(loop, frame, record, before.phase);
    }
    const bool new_screen = load_session_screen(before.phase, local_event);
    if (initials_load) {
        ki_n64_audio_load_end();
    }
    const bool new_media = session_media_changed(&before);
    if (before.extras_playing != frontend.extras_playing) {
        memset(loop->ui.extras_history, 0, sizeof loop->ui.extras_history);
        loop->ui.extras_history_next = 0;
    }
    if (before.phase != frontend.session.phase || extras_changed(&before)) {
        track_ending_clock(&loop->ui);
    }
    if (new_media || new_screen) {
        start_media_epoch(&loop->clock);
    }
    if (frontend.session.phase == KI_SESSION_VICTORY_MOVIE) {
        ki_movie_victory_events(frontend.session.characters[frontend.session.winner],
                                frontend.session.phase_ticks, frontend.session.ticks,
                                frontend.session.winner, optional_audio_event, NULL);
    }
    if (!ui && !loop->stage_loaded) {
        open_stage(loop);
    }
    record->held[0] = output[0];
    record->held[1] = output[1];
    /* Shared session owns input filtering; KiGame derives edges from
     * that effective stream, never from menu confirmation taps. */
    record->pressed[0] = record->pressed[1] = 0;
    return advance;
}
