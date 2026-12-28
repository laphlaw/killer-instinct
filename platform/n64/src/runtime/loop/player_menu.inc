/* The pause menu and the title's Options and Practice. */

static void service_pause_cue(void) {
    if (audio_enabled) {
        ki_n64_audio_service_pause_cue();
    }
}

/* A free display buffer, with the pause cue still playing. */
static surface_t *pause_display_get(void) {
    surface_t *fb;
    ki_n64_audio_service_pause_cue();
    while (!(fb = display_try_get())) {
        ki_n64_audio_service_pause_cue();
    }
    return fb;
}

/* Leave the luminance weights scaled by 256 until both blur passes finish. */
static inline unsigned pause_luma(uint16_t pixel) {
    return 77 * (pixel >> 11) + 150 * (pixel >> 6 & 31) + 29 * (pixel >> 1 & 31);
}

/* Blur five pixels along a row or column, giving the center the most weight
 * and distant neighbors less. Divide after both passes to round only once. */
static inline unsigned pause_filter(unsigned a, unsigned b, unsigned c, unsigned d, unsigned e) {
    return a + 4 * b + 6 * c + 4 * d + e;
}

/* Match the desktop 1-4-6-4-1 blur at full resolution. Five rolling rows
 * keep the sharp pause snapshot available for HUD changes and resume. */
static void draw_pause_blur(uint16_t *output) {
    static unsigned rows[5][320];
    const uint16_t *source = CachedAddr(pause_backdrop);
    for (int y = -2; y < 242; ++y) {
        const uint16_t *line = source + 320 * (y < 0 ? 0 : y > 239 ? 239 : y);
        unsigned *filtered = rows[(y + 2) % 5];
        unsigned a = pause_luma(line[0]), b = a, c = a, d = pause_luma(line[1]);
        for (int x = 0; x < 320; ++x) {
            const unsigned e = pause_luma(line[x < 318 ? x + 2 : 319]);
            filtered[x] = pause_filter(a, b, c, d, e);
            a = b;
            b = c;
            c = d;
            d = e;
        }
        if (y < 2) {
            continue;
        }
        if ((y & 31) == 0) {
            service_pause_cue();
        }
        const unsigned *top = rows[(y - 2) % 5], *above = rows[(y - 1) % 5];
        const unsigned *middle = rows[y % 5], *below = rows[(y + 1) % 5];
        for (int x = 0; x < 320; ++x) {
            const unsigned sum = pause_filter(top[x], above[x], middle[x], below[x], filtered[x]);
            /* Each blur pass has weight 16. Round once and pack gray as RGBA5551. */
            const unsigned gray = (sum + 32768) >> 16;
            *output++ = gray << 11 | gray << 6 | gray << 1 | 1;
        }
    }
}

/* Remember what the frozen frame displayed so expiry redraws it once. */
static unsigned pause_save_notices;

static unsigned save_notices(void) {
    return (ki_n64_records_notice(&frontend.records_store) ? 1u : 0u) |
           (ki_n64_settings_notice() ? 2u : 0u);
}

static void draw_player_menu(surface_t *fb, const KiN64PlayerMenu *menu) {
    surface_t ui = *fb;
    ui.buffer = CachedAddr(fb->buffer);
    const size_t bytes = ui.stride * ui.height;
    data_cache_hit_invalidate(ui.buffer, bytes);
    if (!menu->home && pause_backdrop_active) {
        assert(PhysicalAddr(fb->buffer) != PhysicalAddr(pause_backdrop));
        draw_pause_blur(ui.buffer);
    } else {
        graphics_fill_screen(&ui, graphics_make_color(8, 12, 19, 255));
    }
    pause_save_notices = save_notices();
    ki_n64_player_menu_draw(menu, &ui);
    data_cache_hit_writeback_invalidate(ui.buffer, bytes);
    records_notice(fb);
}

static void open_pause_menu(GameLoop *loop, const GameFrame *frame) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    ki_n64_player_menu_open(menu, KI_PLAYER_PAUSE, false);
    loop->pause_hud_rows = ki_n64_crt_hud_rows();
    if (audio_enabled) {
        ki_n64_audio_begin_pause_cue();
    }
    const bool solo =
        menu->practice.active || (frontend.active && frontend.session.mode == KI_SESSION_ARCADE);
    const unsigned side = solo || (frame->physical_starts & 1u) ? 0 : 1;
    menu->move_fighter = characters[side];
    service_pause_cue();
    flat_display_capture_pause(&vi_count);
}

/* Open the menu that Start or the title asks for. Returns false when the title went on to
 * choosing the Practice fighters instead. */
static bool open_player_menu(GameLoop *loop, const GameFrame *frame) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    if (frame->physical_starts && !frame->local_join && frame->can_pause) {
        open_pause_menu(loop, frame);
        return true;
    }
    if (!((frame->player_edge.a || frame->player_edge.start) &&
          ki_n64_frontend_title_submenu(&frontend) && !frontend.title_scores_open &&
          !frontend.extras_open &&
          (frontend.title_row == KI_N64_TITLE_PRACTICE ||
           frontend.title_row == KI_N64_TITLE_OPTIONS))) {
        return true;
    }
    if (frontend.title_row == KI_N64_TITLE_OPTIONS) {
        ki_n64_player_menu_open(menu, KI_PLAYER_OPTIONS, true);
        frontend.session.idle_ticks = 0;
    } else if ((frame->connected_mask & 1) && !frame->held[0].z &&
               (frame->edge[0].a || frame->edge[0].start)) {
        ki_n64_frontend_start_practice(&frontend, menu->practice.fighters);
        drop_menu_input(&loop->input);
        drop_fight_input(&loop->input);
        restart_clock(&loop->clock);
        return false;
    }
    return true;
}

static void present_player_menu(GameLoop *loop) {
    const KiN64PlayerMenu *menu = &loop->player_menu;
    flat_display_select(false);
    surface_t *fb = audio_enabled && !menu->home ? pause_display_get() : display_get();
    const bool overlay = !menu->home && pause_backdrop_active;
    if (menu->home) {
        uint16_t *pixels = CachedAddr(fb->buffer);
        const bool storm = ki_n64_frontend_draw_storm(&frontend, fb);
        ki_n64_player_menu_draw_home(menu, &frontend.selection, pixels, storm);
        if (storm) {
            data_cache_hit_writeback(pixels, 320 * 240 * sizeof *pixels);
        } else {
            stage_decode_rsp_to_rgba(pixels, pixels);
        }
        records_notice(fb);
    } else {
        draw_player_menu(fb, menu);
    }
    if (overlay) {
        display_show(fb);
    } else {
        flat_display_submit(fb);
    }
    ++loop->frame_count;
}

/* Draw the menu, or redraw the frozen fight if its backdrop needs updating. */
static bool finish_player_menu(GameLoop *loop, GameFrame *frame) {
    const KiN64PlayerMenu *menu = &loop->player_menu;
    const unsigned hud_rows = ki_n64_crt_hud_rows();
    if (menu->page != KI_PLAYER_CLOSED && !menu->home && frame->can_pause &&
        (loop->pause_redraw || loop->pause_hud_rows != hud_rows)) {
        memset(frame->held, 0, sizeof frame->held);
        memset(frame->edge, 0, sizeof frame->edge);
        frame->pause_update = true;
        loop->pause_hud_rows = hud_rows;
        loop->pause_redraw = false;
        service_pause_cue();
        return true;
    }
    if (menu->home) {
        LoopClock *clock = &loop->clock;
        /* Sound runs on the normal tick clock while the title session is held. */
        while (clock->accumulator >= clock->tick_denominator) {
            if (audio_enabled) {
                ki_n64_audio_tick_flat();
            }
            clock->accumulator -= clock->tick_denominator;
        }
    }
    if (menu->page != KI_PLAYER_CLOSED) {
        /* The paused menu is static between inputs. Keep polling at the VI rate. */
        if (frame->paused_at_start && !menu->home && pause_backdrop_active && !frame->edge[0].raw &&
            !frame->edge[1].raw && !menu->notice && pause_save_notices == save_notices()) {
            pause_wait_refresh(&vi_count);
        } else {
            present_player_menu(loop);
        }
    } else {
        if (!menu->home) {
            flat_display_end_pause();
        }
        loop->pause_redraw = false;
        loop->input.resume_blocked[0] = loop->input.resume_blocked[1] = true;
    }
    if (audio_enabled) {
        if (!menu->home && menu->page != KI_PLAYER_CLOSED) {
            ki_n64_audio_service_pause_cue();
        } else if (loop->practice.first_frame) {
            ki_n64_audio_load_service();
        } else {
            ki_n64_audio_pump();
        }
    }
    ki_n64_eeprom_poll();
    ki_n64_frontend_records_poll(&frontend);
    ki_n64_player_settings_poll();
    opt_settings_poll();
    if (!menu->home) {
        restart_clock(&loop->clock);
    }
    return false;
}

/* Returns false when a menu or Practice used the whole frame. */
static bool update_player_menu(GameLoop *loop, GameFrame *frame) {
    KiN64PlayerMenu *menu = &loop->player_menu;
    const KiN64PlayerPage old_page = menu->page;
    if (loop->combo.replay.challenge) {
        if (loop->combo.browsing) {
            combo_browse_update(loop, frame);
        } else if (combo_controls(loop, frame)) {
            return true;
        }
        return finish_player_menu(loop, frame);
    }
    const bool was_open = old_page != KI_PLAYER_CLOSED;
    PracticeRequest request = {.intent = KI_PLAYER_STAY};
    request.practice_selected =
        frontend.practice_selecting && frontend.session.phase == KI_SESSION_CONFIRM &&
        (!audio_enabled || ki_n64_audio_practice_name_played(frontend.session.ticks));
    if (loop->practice.checkpoint.data &&
        (!menu->practice.active || loop->practice.checkpoint.arena != arena)) {
        clear_practice_checkpoint(loop);
    }
    if (!options_open && !was_open && !open_player_menu(loop, frame)) {
        return false;
    }
    if (!options_open && menu->page == KI_PLAYER_CLOSED && menu->practice.active &&
        (frame->connected_mask & 1)) {
        joypad_buttons_t held = frame->held[0];
        if (held.z) {
            request.intent = ki_n64_practice_shortcut(frame->edge[0]);
            /* Any chord consumes this Z press, even if its other button is released first. */
            held.z = false;
            loop->practice.reset_on_z_release =
                !held.raw && (frame->edge[0].z || loop->practice.reset_on_z_release);
        } else {
            if (loop->practice.reset_on_z_release && !frame->debug_start) {
                request.intent = KI_PLAYER_RESTART_PRACTICE;
                request.keep_audio = true;
            }
            loop->practice.reset_on_z_release = false;
        }
    } else {
        loop->practice.reset_on_z_release = false;
    }
    refresh_practice(loop, &request);
    if (!request.refresh_round && !request.practice_selected && request.intent == KI_PLAYER_STAY &&
        !was_open && menu->page == KI_PLAYER_CLOSED) {
        return true;
    }
    const unsigned old_row = menu->row, old_stage = menu->practice_stage;
    const unsigned old_blood = ki_n64_blood_mode_get();
    read_player_menu(loop, frame, old_page, &request);
    if (old_blood != ki_n64_blood_mode_get()) {
        opt_settings_dirty = true;
        debugf("BLOOD_MODE mode=%u tick=%u source=gameplay\n", ki_n64_blood_mode_get(),
               (unsigned)simulation->tick);
    }
    if (request.intent == KI_PLAYER_WATCH_COMBO) {
        combo_watch(loop);
    } else {
        apply_practice_request(loop, &request);
    }
    /* USB debug writes can each wait 100 ms without a host reader. */
    const bool menu_cursor_moved =
        ((menu->page == KI_PLAYER_OPTIONS || menu->page == KI_PLAYER_GAMEPLAY ||
          menu->page == KI_PLAYER_AUDIO || menu->page == KI_PLAYER_COMBO_CHALLENGES ||
          menu->page == KI_PLAYER_FIGHTER_COMBOS ||
          (menu->page == KI_PLAYER_PAUSE && menu->practice.active)) &&
         old_row != menu->row) ||
        (menu->page == KI_PLAYER_PRACTICE_STAGE && old_stage != menu->practice_stage);
    if ((old_page != menu->page || menu_cursor_moved) &&
        (!loop->usb_log || menu->home || menu->page == KI_PLAYER_CLOSED)) {
        debugf("PLAYER_MENU page=%u practice=%u action=%u row=%u stage=%u game_tick=%u\n",
               menu->page, menu->practice.active, request.intent, menu->row, menu->practice_stage,
               (unsigned)simulation->tick);
    }
    drop_fight_input(&loop->input);
    drop_menu_input(&loop->input);
    return finish_player_menu(loop, frame);
}
