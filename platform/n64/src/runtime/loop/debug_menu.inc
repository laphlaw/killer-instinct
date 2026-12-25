/* The debug menu, opened with Z+Start. */

static void navigate_debug_menu(const GameFrame *frame) {
    if (frame->edge[0].d_left || frame->edge[1].d_left) {
        options_page = (options_page + ki_opt_pages() - 1) % ki_opt_pages();
        options_row = 0;
        debugf("OPT_PAGE page=%u\n", options_page);
    }
    if (frame->edge[0].d_right || frame->edge[1].d_right) {
        options_page = (options_page + 1) % ki_opt_pages();
        options_row = 0;
        debugf("OPT_PAGE page=%u\n", options_page);
    }
    unsigned rows = ki_opt_row_count(options_page, opt_shortcuts_revealed);
    options_row %= rows;
    if (frame->edge[0].d_up || frame->edge[1].d_up) {
        options_row = (options_row + rows - 1) % rows;
    }
    if (frame->edge[0].d_down || frame->edge[1].d_down) {
        options_row = (options_row + 1) % rows;
    }
}

static bool reveal_shortcuts_pressed(const GameFrame *frame) {
    for (unsigned p = 0; p < 2; ++p) {
        if ((frame->connected_mask & (1u << p)) && frame->held[p].l && frame->held[p].r &&
            (frame->edge[p].l || frame->edge[p].r)) {
            return true;
        }
    }
    return false;
}

static void select_debug_option(GameLoop *loop, GameFrame *frame) {
    KiN64OptimizationAction action = ki_n64_optimization_action(options_page, options_row);
    if (action == KI_OPT_EYEDOL) {
        if (!frontend.active || frontend.session.mode != KI_SESSION_ARCADE) {
            local_players.human_port = frame->edge[0].a ? 0 : 1;
        }
        frame->debug_eyedol = true;
        options_open = false;
    } else if (action == KI_OPT_CLOCK_5S) {
        KiPractice *practice = &loop->player_menu.practice;
        if (practice->active) {
            /* Only timed Practice runs the timeout cinematic at zero. */
            practice->match_clock = KI_PRACTICE_CLOCK_TEN_SECONDS;
            game.hud.timer_visible = 1;
            game.hud.timer = 5;
            game.hud.timer_fraction = 0;
        } else {
            /* The low byte holds the fraction, the next byte the units digit. */
            game.match_clock = 5u << 8;
            ki_game_arcade_clock_update_hud(&game);
        }
        options_open = false;
    } else if (action == KI_OPT_SOUND) {
        frame->audio_toggle = true;
        opt_sound_enabled = !audio_enabled;
        opt_settings_dirty = true;
    } else {
        opt_action(action);
    }
}

static void start_eyedol_fight(GameLoop *loop) {
    const bool practice = loop->player_menu.practice.active;
    loop->player_menu.practice.active = false;
    const bool arcade = frontend.active && frontend.session.mode == KI_SESSION_ARCADE;
    const unsigned side = arcade ? 0 : local_players.human_port;
    const unsigned palette = frontend.active || practice ? frontend.session.palettes[side] : 0;
    rspq_wait();
    close_stage(loop);
    ki_n64_frontend_debug_eyedol(&frontend, characters[side], palette);
    if (!arcade) {
        original_cpu.arcade_run = false;
    }
    loop->debug.demo = 0;
    loop->ui.capture = false;
    drop_fight_input(&loop->input);
    drop_menu_input(&loop->input);
    restart_clock(&loop->clock);
    loop->clock.accumulator = loop->clock.tick_denominator;
}

static void update_debug_menu(GameLoop *loop, GameFrame *frame) {
    bool toggle =
        (frame->debug_start || (options_open && frame->physical_starts)) && frame->can_pause;
    frame->options_was_open = options_open;
    if (toggle && !options_open) {
        ki_n64_boxing_gym_audio_leave();
    }
    if (toggle) {
        options_open = !options_open;
        if (options_open) {
            options_page = options_row = 0;
            opt_shortcuts_revealed = false;
            opt_memory_sync();
            if (!opt_stage_pending) {
                opt_stage_id = arena;
            }
        }
        debugf("OPTIONS open=%u row=%u tick=%u\n", options_open, options_row,
               (unsigned)simulation->tick);
    }
    if (options_open) {
        if (!opt_shortcuts_revealed && frame->options_was_open && reveal_shortcuts_pressed(frame)) {
            opt_shortcuts_revealed = true;
        }
        navigate_debug_menu(frame);
        if (frame->edge[0].a || frame->edge[1].a) {
            select_debug_option(loop, frame);
        }
    }
    if (toggle || frame->options_was_open || options_open) {
        /* Menu controls never leak into gameplay or the session Start path. */
        memset(frame->held, 0, sizeof frame->held);
        memset(frame->edge, 0, sizeof frame->edge);
    }
    if (frame->options_was_open && !options_open) {
        const uint64_t begin = get_ticks();
        if (audio_enabled) {
            ki_n64_audio_reset(ki_n64_arena_spec(arena)->music);
        }
        const uint64_t elapsed = get_ticks() - begin;
        loop->clock.previous += elapsed;
        loop->clock.last_frame_start += elapsed;
    }
    if (frame->debug_eyedol) {
        start_eyedol_fight(loop);
    }
}
