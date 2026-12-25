/* A frame of the fight: background, fighters, HUD and what a present starts or measures. */

/* How the world behind the HUD was drawn. */
typedef struct {
    bool composed;             /* the arena drew everything, fighters included */
    bool flash_replaces_world; /* the solid hit flash covers everything below the HUD */
    bool tint_cached;          /* the backdrop already includes pre-actor tint */
    bool fighters_prepared;
} FightDraw;

static void service_audio_load(void) {
    if (ki_n64_audio_load_active()) {
        ki_n64_audio_load_service();
    }
}

static unsigned fight_scroll(const GameLoop *loop) {
    unsigned scroll = ki_n64_arena_camera_scroll(arena, simulation->camera_x_q8);
    /* Deliberate visual-only experiment on retained flat arenas. The
     * simulation camera and fighter positions remain original. Holding
     * both frame index and motion fraction freezes background animation. */
    if (freeze_background && is_flat_stage(arena)) {
        if (frozen_arena != arena) {
            frozen_arena = arena;
            frozen_scroll = scroll;
        }
        scroll = frozen_scroll;
        if (KI_SESSION_TELEMETRY(loop->frame_count % 60 == 0)) {
            debugf("BACKGROUND_SCROLL frozen=%u actual=%u arena=%u tick=%u\n", frozen_scroll,
                   ki_n64_arena_camera_scroll(arena, simulation->camera_x_q8), arena,
                   (unsigned)simulation->tick);
        }
    }
    return background_coarse_scroll(arena, scroll);
}

static void report_background_sampling(unsigned active) {
    unsigned np[8];
    ki_stage_nearest_stats(np, 8);
    debugf("BG_SAMPLE_ACTIVE desired=%u active=%u arena=%u tick=%u gather=%u full=%u "
           "fingerprint=%08lx\n",
           bg_sample_fast, active, arena, (unsigned)simulation->tick, np[0], np[1],
           (unsigned long)ki_stage_nearest_validated_fingerprint());
    sampling_report.active = active;
    sampling_report.arena = arena;
}

static bool warehouse_can_forecast(const GameLoop *loop, const GameFrame *frame) {
    return arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE && loop->stage.loaded && frontend.active &&
           ki_n64_bg_controls_get(KI_BG_DIRECT) && frontend.session.phase == KI_SESSION_FIGHT &&
           !options_open && !frame->pause_update && !freeze_background &&
           !ki_feedback_region_mode && !camera_rows(simulation) && !simulation->shake_active &&
           !game.combat.announcer.danger_dialog && !game.combat.finishing.tint &&
           !game.combat.finishing.tint_target && !game.combat.finishing.flash_draw;
}

static void prepare_fight_background(GameLoop *loop, GameFrame *frame) {
    KiN64ArenaRenderer *stage = &loop->stage;
    frame->render_scroll = fight_scroll(loop);
    uint64_t stage_start = get_ticks();
    if (frame->early_scroll != frame->render_scroll) {
        if (warehouse_can_forecast(loop, frame)) {
            ki_n64_stage_prepare_warehouse(&stage->flat, frame->render_scroll);
        } else {
            ki_n64_arena_prepare(stage, frame->render_scroll);
        }
    }
    service_audio_load();
    unsigned sample_active = bg_sample_available(stage) && ki_stage_nearest_active();
    if (!frame->pause_update &&
        (sample_active != sampling_report.active || arena != sampling_report.arena)) {
        report_background_sampling(sample_active);
    }
    if (options_open && opt_audit_pending && bg_sample_available(stage)) {
        ki_n64_bg_controls_audit(&stage->flat);
        opt_audit_pending = false;
    }
    frame->prepare_us = TIMER_MICROS(frame->early_stage_ticks + get_ticks() - stage_start);
}

/* Whether the arena paints every pixel by itself, so any free buffer will do. */
static bool arena_redraws_fully(const GameLoop *loop) {
    const KiN64ArenaRenderer *stage = &loop->stage;
    switch (arena) {
    case KI1_STAGE_DESERT_ROOFTOP:
        return loop->stage_loaded && ki_desert_rooftop_full_redraw(stage->projected, &game);
    case KI1_STAGE_CASTLE_ROOFTOP:
        return loop->stage_loaded && ki_castle_rooftop_full_redraw(stage->castle_rooftop, &game);
    case KI1_STAGE_CHICAGO_ROOFTOP:
        return loop->stage_loaded && ki_chicago_rooftop_full_redraw(stage->chicago_rooftop, &game);
    case KI1_STAGE_CANYON:
        return stage->coliseum_bound;
    case KI1_STAGE_SKY_PLATFORM:
        return stage->sky_platform && stage->sky_platform->mode == 1;
    case KI1_STAGE_COLISEUM:
        return true;
    default:
        return false;
    }
}

static surface_t *wait_for_fight_surface(const GameLoop *loop, const GameFrame *frame) {
    if (frame->pause_update && audio_enabled) {
        return pause_display_get();
    }
    if (loop->practice.first_frame && audio_enabled) {
        surface_t *fb;
        while (!(fb = display_try_get())) {
            ki_n64_audio_load_service();
        }
        return fb;
    }
    return display_get();
}

static surface_t *acquire_fight_surface(const GameLoop *loop, GameFrame *frame) {
    const bool redraws_fully = arena_redraws_fully(loop);
    const bool falling = simulation->stage_fall_scene.disabled;
    const KiFinishingState *finishing = &game.combat.finishing;
    /* Danger dims pixels from this draw and does not read a prior frame. */
    const bool stage_full = redraws_fully && !falling && !finishing->tint &&
                            !finishing->tint_target && !finishing->flash_draw;
    const bool buffered_fight = loop->stage_loaded && !options_open &&
                                fight_presentation_active(loop->player_menu.practice.active) &&
                                !ki_feedback_region_mode && (ki_arena_spec(arena) || stage_full);
    if (flat_display_select(buffered_fight && !frame->pause_update)) {
        debugf("FLAT_BUFFER_POLICY count=%" PRIu32 " arena=%u phase=%u\n",
               display_get_num_buffers(), arena, frontend.session.phase);
    }
    uint64_t acquire_start = get_ticks();
    surface_t *fb = wait_for_fight_surface(loop, frame);
    const bool rooftop = arena == KI1_STAGE_DESERT_ROOFTOP || arena == KI1_STAGE_CASTLE_ROOFTOP ||
                         arena == KI1_STAGE_CHICAGO_ROOFTOP;
    if (frame->pause_update || (!falling && rooftop && !redraws_fully)) {
        flat_display_restore_rows(fb, 0, 240);
    }
    frame->acquire_us = TIMER_MICROS(get_ticks() - acquire_start);
    return fb;
}

static bool copy_finisher_backdrop(const uint16_t *source, surface_t *fb, const KiGame *state) {
    const int shift = camera_rows(&state->simulation);
    if (!shift) {
        return copy_backdrop_with_fighter_prepare(source, fb, state);
    }

    /* The shake retains the uncovered rows from the previous display buffer.
     * Only those rows still need the arcade tint. Each row starts on a complete
     * four-pixel group, so its packed subtraction is independent of the rest. */
    flat_display_restore_edges(fb, shift);
    const int first = shift > 0 ? 0 : 240 + shift;
    surface_t edge =
        surface_make_linear((uint16_t *)fb->buffer + first * 320, FMT_RGBA16, 320, abs(shift));
    ki_fighters_tint(&edge, &state->combat.finishing, 0);
    surface_t tinted = surface_make_linear((void *)source, FMT_RGBA16, 320, 240);
    rdpq_attach(fb, NULL);
    rdpq_set_mode_copy(false);
    rdpq_tex_blit(&tinted, 0, shift, NULL);
    rdpq_detach_wait();
    ki_fighters_prepare_early(fb, state);
    return true;
}

static bool draw_tinted_backdrop(KiN64ArenaRenderer *stage, surface_t *fb, FightDraw *draw) {
    if (draw->composed || draw->flash_replaces_world || options_open || !ki_arena_spec(arena)) {
        return false;
    }
    const KiFinishingState *finishing = &game.combat.finishing;
    if (finishing->tint || finishing->tint_target) {
        draw->fighters_prepared = ki_stage_finisher_back(&stage->flat, fb, camera_rows(simulation),
                                                         &game, copy_finisher_backdrop);
        return draw->fighters_prepared;
    }
    const bool direct_tint =
        frontend.active && frontend.session.phase == KI_SESSION_FIGHT &&
        (arena == KI1_STAGE_MOUNTAIN_TEMPLE || arena == KI1_STAGE_CASTLE_INTERIOR);
    return ki_stage_danger_back(
        &stage->flat, fb, camera_rows(simulation), game.combat.announcer.danger_dialog, &game,
        arena == KI1_STAGE_SKULL_CHAMBER && frontend.session.phase == KI_SESSION_FIGHT
            ? copy_backdrop_with_fighter_prepare
            : NULL,
        direct_tint ? ki_fighters_prepare_early : NULL, &draw->fighters_prepared);
}

/* Whether a finished backdrop image is ready to copy while the fighters prepare. */
static bool publish_backdrop(GameLoop *loop, bool draw_backdrop) {
    if (!loop->stage_loaded || !ki_arena_spec(arena)) {
        return false;
    }
    KiStage *flat = &loop->stage.flat;
    const bool stable_warp = draw_backdrop && frontend.active &&
                             frontend.session.phase == KI_SESSION_FIGHT && !options_open &&
                             !ki_feedback_region_mode && !simulation->shake_active &&
                             simulation->camera_y_q8 == CAMERA_REST_Y_Q8;
    const bool published = ki_n64_stage_materialize_stable(flat, stable_warp);
    /* At integer scrolls, the coarse image is produced on the same RSP
     * queue as the copy, ahead of its completion marker. */
    const bool coarse_copy = (arena == KI1_STAGE_ALTAR || arena == KI1_STAGE_MOUNTAIN_TEMPLE) &&
                             stable_warp && flat->scroll >= 0 && !(flat->scroll & 7) &&
                             ki_stage_nearest_active();
    return (published || coarse_copy) &&
           (arena == KI1_STAGE_BOXING_GYM || arena == KI1_STAGE_MOUNTAIN_TEMPLE ||
            arena == KI1_STAGE_TIGER_SHRINE || arena == KI1_STAGE_ALTAR) &&
           !freeze_background && screen_effects_idle();
}

/* Whether the fighters can prepare while the RSP warps the backdrop. */
static bool prepares_during_warp(const surface_t *fb) {
    return frontend.active && is_flat_stage(arena) && frontend.session.phase == KI_SESSION_FIGHT &&
           !options_open && !ki_feedback_region_mode && !freeze_background && !KI_SURFACE_BGR(fb) &&
           screen_effects_idle();
}

static void prepare_warehouse_fighters(surface_t *frame, const KiGame *g) {
    mix_warehouse_audio();
    ki_fighters_prepare_early(frame, g);
}

static void draw_fight_world(GameLoop *loop, GameFrame *frame, surface_t *fb, FightDraw *draw) {
    KiN64ArenaRenderer *stage = &loop->stage;
    uint64_t draw_start = get_ticks();
    draw->composed = compose_arena_frame(stage, fb);
    service_audio_load();
    /* The solid flash overwrites every world pixel before the HUD.
     * Keep stage preparation and the fighter presentation state current. */
    draw->flash_replaces_world = !draw->composed && ki_arena_spec(arena) && solid_flash(fb);
    draw->tint_cached = draw_tinted_backdrop(stage, fb, draw);
    const bool draw_backdrop = !draw->composed && !draw->tint_cached && !draw->flash_replaces_world;
    const bool copy_backdrop = publish_backdrop(loop, draw_backdrop);
    if (draw_backdrop) {
        if (ki_arena_spec(arena)) {
            flat_display_restore_edges(fb, camera_rows(simulation));
        }
        void (*prepare)(surface_t *, const KiGame *) =
            warehouse_mix_pending ? prepare_warehouse_fighters : ki_fighters_prepare_early;
        draw->fighters_prepared = ki_n64_arena_back_with_copy(
            stage, fb, &game, copy_backdrop ? copy_backdrop_with_fighter_prepare : NULL,
            prepares_during_warp(fb) ? prepare : NULL);
    }
    mix_warehouse_audio();
    finish_deferred_audio();
    if (frame->pause_update) {
        service_pause_cue();
    }
    service_audio_load();
    if (stage->chicago_rooftop) {
        ki_chicago_rooftop_finish_monitor(stage->chicago_rooftop);
    }
    frame->draw_us = TIMER_MICROS(get_ticks() - draw_start);
}

static void tint_fight_world(surface_t *fb, FightDraw *draw) {
    const unsigned danger = game.combat.announcer.danger_dialog;
    const KiFinishingState *finishing = &game.combat.finishing;
    unsigned level = danger & 63;
    if (level >= 32) {
        level ^= 63;
    }
    if ((arena == KI1_STAGE_CASTLE_INTERIOR || arena == KI1_STAGE_SKULL_CHAMBER) && !options_open &&
        frontend.session.phase == KI_SESSION_FIGHT && !finishing->tint && !finishing->tint_target &&
        danger && !draw->fighters_prepared && !KI_SURFACE_BGR(fb) && fb->width == 320 &&
        fb->height == 240 && fb->stride == 640 &&
        ki_n64_danger_tint_queue(fb->buffer, fb->buffer, level >> 2)) {
        /* The backdrop is ready. Prepare fighter-owned assets while
         * the RSP tints it, then wait before touching its pixels. */
        ki_fighters_prepare_early(fb, &game);
        rspq_wait();
        draw->fighters_prepared = true;
    } else {
        ki_fighters_tint(fb, finishing, danger);
    }
}

static void draw_fight_actors(GameLoop *loop, GameFrame *frame, surface_t *fb, FightDraw *draw) {
    uint64_t sprite_start = get_ticks();
    if (draw->flash_replaces_world) {
        ki_fighters_present(&game);
        ki_fighters_prepare_draw(fb, simulation);
        ki_hit_effects_draw_us = 0;
        ki_fighters_flash(fb, game.combat.finishing.flash_draw);
    } else if (!draw->composed) {
        bool alpha_ready =
            !draw->tint_cached && ki_arena_spec(arena) && !game.combat.finishing.tint &&
            !game.combat.finishing.tint_target &&
            ki_stage_zero_danger_alpha(&loop->stage.flat, fb, game.combat.announcer.danger_dialog);
        if (!draw->tint_cached && !alpha_ready) {
            tint_fight_world(fb, draw);
        }
        if (!draw->fighters_prepared) {
            ki_fighters_present(&game);
        }
        ki_n64_body_cache_set(arena == KI1_STAGE_MOUNTAIN_TEMPLE && !options_open &&
                              frontend.active && frontend.session.phase == KI_SESSION_FIGHT);
        ki_hit_effects_draw_state(fb, simulation, &game.effects);
        ki_n64_body_cache_set(false);
        ki_n64_arena_front(&loop->stage, fb, &game);
        ki_fighters_finish(fb, &game.combat.finishing);
    }
    frame->sprite_us = TIMER_MICROS(get_ticks() - sprite_start);
}

static void draw_fight_overlays(GameLoop *loop, GameFrame *frame, surface_t *fb) {
    const LoopPractice *practice = &loop->practice;
    uint64_t overlay_start = get_ticks();
    frame->shape_count = loop->debug.boxes ? debug_polygons(fb, simulation) : 0;
    if (!ki_n64_effects_extras()) {
        data_cache_hit_writeback_invalidate(CachedAddr(fb->buffer), 153600);
        graphics_set_color(graphics_make_color(255, 255, 0, 255), 0);
        graphics_draw_text(fb, 8, 214, "EXTRAS OFF");
    }
    ki_n64_effects_profile_frame(loop->frame_count, (unsigned)simulation->tick, simulation->stage);
    KI_SP_FRAME(simulation->stage, (unsigned)simulation->tick);
    frame->overlay_us = TIMER_MICROS(get_ticks() - overlay_start);
    records_notice(fb);
    if (loop->player_menu.practice.active && practice->notice &&
        get_ticks() < practice->notice_until) {
        data_cache_hit_writeback_invalidate(CachedAddr(fb->buffer), fb->stride * fb->height);
        graphics_set_color(graphics_make_color(255, 255, 255, 255),
                           graphics_make_color(0, 0, 0, 255));
        graphics_draw_text(fb, 12, 216, practice->notice);
    }
}

/* A fresh backdrop from the frozen fight. */
static void show_paused_fight(GameLoop *loop, surface_t *fb) {
    flat_display_refresh_pause(fb);
    service_pause_cue();
    draw_player_menu(fb, &loop->player_menu);
    display_show(fb);
    ++loop->frame_count;
    service_pause_cue();
    restart_clock(&loop->clock);
}

static void finish_practice_load(GameLoop *loop) {
    loop->practice.first_frame = false;
    if (audio_enabled) {
        ki_n64_audio_load_end();
        const uint8_t *music = ki_n64_arena_spec(arena)->music;
        ki_n64_audio_stage_music(music, frontend.session.ticks);
        debugf("PRACTICE_LOAD_AUDIO gaps=%u music=%u\n",
               ki_n64_audio_gap_count() - loop->practice.load_gaps, music[0]);
    }
    loop->clock.previous = get_ticks();
}

static void capture_performance(const GameFrame *frame) {
    perf_canyon_render_path =
        arena == KI1_STAGE_CANYON ? ki_canyon_render_path : KI_CANYON_PATH_UNKNOWN;
    if (!KI_SESSION_CAPTURE_FRAME(frame->cpu_us, frame->draw_us, frame->sprite_us, frame->hud_us)) {
        perf_submit(&game, &frontend.session, effective_held, frame->cpu_us, frame->draw_us,
                    frame->sprite_us, frame->hud_us);
    }
}

static void show_fight(GameLoop *loop, const GameFrame *frame, surface_t *fb) {
    LoopClock *clock = &loop->clock;
    if (frame->handoff_present_pending) {
        ki_n64_audio_handoff_before_present();
    }
    KI_SESSION_BEFORE_PRESENT(fb, (unsigned)simulation->tick);
    flat_display_submit(fb);
    ++loop->frame_count;
    KI_SESSION_FRAME_SHOWN(vi_count, frame->cpu_us, frame->prepare_us, frame->acquire_us,
                           frame->draw_us, frame->sprite_us, frame->hud_us, frame->render_scroll);
    if (loop->practice.first_frame) {
        finish_practice_load(loop);
    }
    const bool session_fight = frontend.active && frontend.session.phase == KI_SESSION_FIGHT;
    if (perf_capture && !options_open && session_fight) {
        capture_performance(frame);
    }
    if (frame->handoff_present_pending) {
        ki_n64_audio_handoff_present(fb->buffer, ki_n64_arena_spec(arena)->music,
                                     frontend.session.ticks);
        KI_AUDIO_TRACE(publish());
        clock->previous = get_ticks();
        clock->accumulator = 0;
    }
    if (session_fight) {
        ki_n64_audio_handoff_fight(frontend.session.ticks);
    }
    if (!quiet_usb_log &&
        (loop->debug.profile || !loop->usb_log || frontend.session.phase == KI_SESSION_RESULT)) {
        ki_n64_audio_handoff_report();
    }
    if (frame->paused_at_start) {
        clock->previous = get_ticks();
    }
}

static void count_fps(void) {
    if (show_fps && !options_open) {
        uint64_t fps_now = get_ticks();
        if (!fps.window) {
            fps.window = fps_now;
        }
        ++fps.frames;
        if (fps_now - fps.window >= TICKS_PER_SECOND) {
            fps.tenths =
                (unsigned)((uint64_t)fps.frames * 10u * TICKS_PER_SECOND / (fps_now - fps.window));
            debugf("FPS_DISPLAY tenths=%u frames=%u window_us=%u tick=%u\n", fps.tenths, fps.frames,
                   TIMER_MICROS(fps_now - fps.window), (unsigned)simulation->tick);
            fps.frames = 0;
            fps.window = fps_now;
        }
    } else if (options_open) {
        fps.window = 0;
        fps.frames = 0;
    }
}

static void run_fight_frame(GameLoop *loop, GameFrame *frame) {
    FightDraw draw = {0};
    prepare_fight_background(loop, frame);
    surface_t *fb = acquire_fight_surface(loop, frame);
    draw_fight_world(loop, frame, fb, &draw);
    draw_fight_actors(loop, frame, fb, &draw);
    uint64_t hud_start = get_ticks();
    draw_frame_hud(fb, draw.composed, &loop->player_menu.practice);
    frame->hud_us = TIMER_MICROS(get_ticks() - hud_start);
    if (frontend.active) {
        draw_session_prompt(fb);
    }
    ki_n64_arena_finish(&loop->stage, fb);
    if (frame->hash_edge) {
        ki_native_frame_check(fb, simulation, frame->render_scroll);
    }
    draw_fight_overlays(loop, frame, fb);
    if (loop->combo.replay.challenge) {
        draw_combo_challenge(fb, &loop->combo);
    }
    if (frame->pause_update) {
        show_paused_fight(loop, fb);
        return;
    }
    show_fight(loop, frame, fb);
    if (arena == KI1_STAGE_INDUSTRIAL_WAREHOUSE) {
        ki_n64_stage_forecast_warehouse(&loop->stage.flat, warehouse_can_forecast(loop, frame));
    }
    count_fps();
    pump_game_audio();
    ki_n64_boxing_gym_audio_prefetch();
    report_frame(loop, frame);
}
