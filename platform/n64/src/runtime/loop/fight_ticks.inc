/* The game ticks that are due, with the audio of each, up to the next frame worth drawing. */

/* The controllers' input of one tick. Held presses go to the first tick that can use them. */
static KiTickInput read_tick_input(GameLoop *loop, const GameFrame *frame) {
    LoopInput *input = &loop->input;
    KiInput step[2] = {frame->input[0], frame->input[1]};
    for (unsigned p = 0; p < 2; ++p) {
        step[p].pressed_attacks = input->attacks[p];
        step[p].pressed_up = input->up[p];
        input->attacks[p] = 0;
        input->up[p] = false;
    }
    if (loop->debug.demo) {
        demo_input(simulation->tick, loop->debug.demo, step);
    }
    return ki_n64_tick_record(&game, step);
}

/* Returns false if the recovered CPU could not go on. */
static bool step_original_cpu(KiTickInput *record) {
    bool fight = !frontend.active || frontend.session.phase == KI_SESSION_FIGHT ||
                 ki_session_eyedol_cpu_active(&frontend.session) ||
                 (frontend.session.phase == KI_SESSION_ATTRACT_DEMO &&
                  frontend.session.phase_ticks >= KI_SESSION_READY_TICKS);
    const unsigned cpu = game.combat.cpu_mask != 1;
    record->held[cpu] = record->pressed[cpu] = 0;
    if (!fight || original_cpu.attract_profile) {
        record->held[cpu ^ 1] = record->pressed[cpu ^ 1] = 0;
    }
    return fight ? ki_arcade_ai_step(&original_cpu, &game, ki_hit_effects_bank(), record,
                                     optional_audio_event, NULL)
                 : ki_arcade_ai_step_quiet(&original_cpu, &game, ki_hit_effects_bank(), record,
                                           optional_audio_event, NULL);
}

/* Prepare the background of the next frame between the last due tick and its audio. */
static void prepare_background_early(GameLoop *loop, GameFrame *frame) {
    if (!loop->stage.loaded || freeze_background || !ki_arena_spec(arena)) {
        return;
    }
    if (game.combat.announcer.danger_dialog && !game.combat.finishing.tint &&
        !game.combat.finishing.tint_target) {
        unsigned scroll = ki_n64_arena_camera_scroll(arena, simulation->camera_x_q8);
        ki_stage_danger_prefetch(&loop->stage.flat, background_coarse_scroll(arena, scroll),
                                 camera_rows(simulation), game.combat.announcer.danger_dialog);
    }
    const bool temple_fight = arena == KI1_STAGE_MOUNTAIN_TEMPLE && frontend.active &&
                              frontend.session.phase == KI_SESSION_FIGHT && !options_open &&
                              screen_effects_idle();
    if (temple_fight || frame_has_shadow(&game.effects)) {
        unsigned next_scroll = background_coarse_scroll(
            arena, ki_n64_arena_camera_scroll(arena, simulation->camera_x_q8));
        if (next_scroll != (unsigned)loop->stage.flat.scroll) {
            uint64_t begin = get_ticks();
            ki_n64_arena_prepare(&loop->stage, next_scroll);
            frame->early_stage_ticks = get_ticks() - begin;
            if (perf_capture) {
                perf_load_us = TIMER_MICROS(frame->early_stage_ticks);
            }
            frame->early_scroll = next_scroll;
        }
    }
}

/* Whether the tick moved a movie to a picture that must be on screen before the next cue. */
static bool movie_picture_due(LoopClock *clock, const OpeningPicture *shown) {
    /* Give each new attract picture a draw before catching up more ticks.
     * Retain the outstanding time so the movie and audio stay on the arcade clock. */
    if (cart_home_attract(&frontend) && !frontend.extras_open &&
        clock->accumulator >= clock->tick_denominator) {
        const OpeningPicture next = opening_picture(&frontend);
        return next.active && (!shown->active || next.scene != shown->scene ||
                               next.picture != shown->picture);
    }
    if (!(frontend.extras_playing || frontend.session.phase == KI_SESSION_BOSS_MOVIE ||
          frontend.session.phase == KI_SESSION_ENDING_MOVIE ||
          frontend.session.phase == KI_SESSION_CREDITS ||
          frontend.session.phase == KI_SESSION_VICTORY_MOVIE ||
          frontend.session.phase == KI_SESSION_VERSUS_MOVIE)) {
        return false;
    }
    const OpeningPicture next = opening_picture(&frontend);
    /* Present each VS picture before advancing past it. Leave overdue
     * ticks queued so the next pass still services their audio. */
    const bool follow_versus_clock = frontend.extras_playing && next.versus && shown->versus;
    /* Present the first credits picture at the transition. After
     * that, process the due cues and PCM before drawing the latest
     * scroll position. Discarding tick debt starves the DAC. */
    const bool follow_credits_clock =
        next.scene == CART_CREDITS_PICTURE && shown->active && shown->scene == CART_CREDITS_PICTURE;
    if (!next.ending && !follow_versus_clock && !follow_credits_clock && next.active &&
        (next.versus || next.scene >= 32) &&
        (!shown->active || next.versus != shown->versus || next.scene != shown->scene ||
         next.picture != shown->picture)) {
        if (next.scene == CART_VICTORY_PICTURE) {
            clock->accumulator %= clock->tick_denominator;
        }
        return true;
    }
    return false;
}

/* Whether the front end must draw what this tick changed before it runs another. */
static bool frontend_frame_due(GameLoop *loop, const GameFrame *frame, int prior_ladder_scroll) {
    LoopClock *clock = &loop->clock;
    if (frame->skipped_ladder) {
        return true;
    }
    if (frontend.active && frontend.session.phase == KI_SESSION_LADDER &&
        prior_ladder_scroll != frontend.session.ladder_scroll) {
        /* Present each authored scroll step, even when a draw spans
         * more than one source interval. */
        /* Audio keeps wall time while the ladder shows each step. */
        while (clock->accumulator >= clock->tick_denominator) {
            if (audio_enabled) {
                ki_n64_audio_tick_flat();
            }
            clock->accumulator -= clock->tick_denominator;
        }
        return true;
    }
    if (frontend.extras_playing && frontend.extras_revision != loop->ui.extras_revision) {
        clock->accumulator %= clock->tick_denominator;
        return true;
    }
    return movie_picture_due(clock, &loop->ui.opening);
}

/* Slow layered drawing must not hide PCM checkpoints behind60
 * rendered frames. Observe only completed simulation/audio ticks;
 * unsigned subtraction retains the interval across tick wrap.
 * Every match reset above starts a fresh observation epoch. */
static void report_slow_arena_audio(GameLoop *loop) {
    unsigned complete_tick = (unsigned)simulation->tick;
    if ((arena == KI1_STAGE_COLISEUM || arena == KI1_STAGE_CANYON ||
         arena == KI1_STAGE_DESERT_ROOFTOP || arena == KI1_STAGE_SKY_PLATFORM ||
         arena == KI1_STAGE_CASTLE_ROOFTOP || arena == KI1_STAGE_CHICAGO_ROOFTOP) &&
        !ki_n64_frontend_ui(&frontend) && (unsigned)(complete_tick - loop->last_audio_tick) >= 60) {
        ki_n64_audio_report(loop->frame_count, complete_tick);
        loop->last_audio_tick = complete_tick;
    }
}

/* Whether to draw a frame although more ticks are due. */
static bool yield_backlog(GameLoop *loop, const GameFrame *frame) {
    LoopClock *clock = &loop->clock;
    /* Keep the overdue tick debt. Poll/present between costly ticks so
     * this explicitly unaccepted lab stays controllable. No tick,
     * simulation delta, animation frame or feedback generation drops. */
    if (arena == KI1_STAGE_CHICAGO_ROOFTOP &&
        ki_chicago_rooftop_layer(KI_CHICAGO_ROOFTOP_MONITOR)) {
        clock->backlog_guard = clock->accumulator >= clock->tick_denominator;
        return true;
    }
    /* A slow Chicago Rooftop match can leave minutes of due work. Do not drain
     * that inherited debt through an entire next fight without polling
     * input/presenting. Yield after one source-period of CPU work; keep
     * every pending tick, the fixed delta and all audio. Other arenas
     * still advance multiple ticks per presentation while catching up. */
    if (clock->backlog_guard && get_ticks() - frame->start >= clock->catchup_quantum) {
        ++clock->backlog_yields;
        if (clock->backlog_yields <= 3 || KI_SESSION_TELEMETRY(loop->frame_count % 60 == 0)) {
            debugf("MOONLIT_BACKLOG_YIELD frame=%u arena=%u tick=%u debt_ticks=%llu "
                   "work_us=%u quantum_us=%u yields=%u retained=1\n",
                   loop->frame_count, arena, (unsigned)simulation->tick,
                   (unsigned long long)(clock->accumulator / clock->tick_denominator),
                   TIMER_MICROS(get_ticks() - frame->start), TIMER_MICROS(clock->catchup_quantum),
                   clock->backlog_yields);
        }
        return true;
    }
    return false;
}

/* Inlined, so that the game ticks run at the loop's stack depth. See main(). */
static inline __attribute__((always_inline)) void run_due_ticks(GameLoop *loop, GameFrame *frame) {
    LoopClock *clock = &loop->clock;
    KiPractice *practice = &loop->player_menu.practice;
    while (!options_open && clock->accumulator >= clock->tick_denominator) {
        const bool was_ready = frontend.active && frontend.session.phase == KI_SESSION_READY;
        const int prior_ladder_scroll =
            frontend.active && frontend.session.phase == KI_SESSION_LADDER
                ? frontend.session.ladder_scroll
                : -1;
        KiTickInput record = read_tick_input(loop, frame);
        const bool challenge = loop->combo.replay.challenge != NULL;
        const bool advance = challenge || !frontend.active || step_session(loop, frame, &record);
        if (advance && !challenge &&
            !ki_practice_prepare_tick(practice, &game, &record,
                                      audio_enabled ? ki_n64_audio_event : NULL, NULL)) {
            debugf("PRACTICE_TIMEOUT cinematic could not start\n");
        }
        if (advance && !challenge && practice->active) {
            static unsigned logged_hits, logged_life;
            const KiVitalState *dummy = &game.combat.vitals[1];
            if (dummy->received_hits != logged_hits) {
                logged_hits = dummy->received_hits;
                debugf("PRACTICE_DUMMY_HIT hits=%u damage=%d guard=%u auto_block=%u\n", logged_hits,
                       (int)logged_life - (int)dummy->life_q8, game.combat.guards[1].active,
                       practice->auto_block_armed);
            }
            logged_life = dummy->life_q8;
        }
        KI_SESSION_TICK_INPUT(&record, {
            clock->accumulator = 0;
            break;
        });
        effective_held[0] = record.held[0];
        effective_held[1] = record.held[1];
        if (advance) {
            ki_n64_chicago_rooftop_tick_begin(&loop->stage, &game);
        }
        const unsigned prior_combo_timer = game.combat.announcer.timer[0];
        const unsigned prior_round_ticks = game.combat.round_ticks;
        if (challenge) {
            combo_step(loop, record, false);
        } else if (advance && KI_SESSION_CPU_ENABLED(game.combat.cpu_mask)) {
            const bool ok = step_original_cpu(&record);
            KI_SESSION_CPU_STEP(ok, &original_cpu, break);
            if (!ok) {
                ki_n64_fatal("Original CPU stopped: %s source=%08lx read=%08lx",
                             original_cpu.stop_reason ? original_cpu.stop_reason : "unknown",
                             (unsigned long)original_cpu.source_pc,
                             (unsigned long)original_cpu.read_address);
            }
            cpu_difficulty = game.cpu_ai_globals.difficulty;
        } else if (advance && !ki_game_step_sound(&game, ki_hit_effects_bank(), &record, NULL, NULL,
                                                  NULL, optional_audio_event, practice)) {
            ki_n64_fatal("Invalid tick input");
        }
        if (advance && !challenge && practice->active) {
            KiComboKind kind;
            const unsigned hits = ki_combo_practice_result(&game, 0, prior_combo_timer, &kind);
            if (hits) {
                ki_n64_combo_record(characters[0], kind, hits);
            }
        }
        if (frontend.active && !practice->active) {
            ki_game_arcade_clock_update_hud(&game);
        }
        /* After the Ultra and final knockdown, refill before drawing the result. */
        if (advance && !challenge && ki_practice_skips_ultra_victory(practice, &game) &&
            (game.combat.finishing.result_owner & 1) && game.combat.vitals[1].defeated) {
            refill_practice_in_place(practice, true);
        }
        if (advance && !challenge && ki_practice_missed_finisher(practice, &game)) {
            const PracticeRequest retry = {.refresh_round = true, .reset_practice = true};
            apply_practice_request(loop, &retry);
        }
        /* C33C plays a distinct READY after a first-bar refill. Trigger on the
         * countdown edge so a held frame cannot repeat the announcement. */
        if (advance && !challenge && prior_round_ticks > 80 && game.combat.round_ticks == 80 &&
            !(frontend.active && frontend.session.cabinet &&
              frontend.session.phase == KI_SESSION_ATTRACT_DEMO)) {
            const KiSoundEvent cue = {
                .tick = frontend.active ? frontend.session.ticks : simulation->tick,
                .source = 0x8800c38c,
                .value = arena == KI1_STAGE_SKY_PLATFORM ? 1360 : 1386,
                .direct = 1,
            };
            optional_audio_event(NULL, &cue);
        }
        KI_SESSION_TICK_DONE(advance, &record, break);
        if (advance) {
            ki_n64_chicago_rooftop_tick_end(&loop->stage, &game);
        }
        if (advance && audio_enabled && last_due_tick(clock)) {
            prepare_background_early(loop, frame);
        }
        service_tick_audio(loop, frame, advance);
        clock->accumulator -= clock->tick_denominator;
        /* Present the first fight tick at the Ready boundary. A second due
         * tick stays in the accumulator for the next frame. */
        if (was_ready && frontend.session.phase == KI_SESSION_FIGHT) {
            break;
        }
        if (frontend_frame_due(loop, frame, prior_ladder_scroll) ||
            perf_save_due(&frontend.session)) {
            break;
        }
        report_slow_arena_audio(loop);
        if (yield_backlog(loop, frame)) {
            break;
        }
    }
    if (clock->accumulator < clock->tick_denominator) {
        clock->backlog_guard = false;
    }
}
